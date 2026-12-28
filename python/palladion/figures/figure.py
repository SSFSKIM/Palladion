"""A solid figure that acts: its file, its card and its words, worked out here for as many moments as are asked.

This is the plain form, in numpy, that the words are made with and that answers questions while a script is written. What `Figure.said` and the
rig make of a pose's values is recorded from it as steps for the engine (`tape.py`); the values, of the time alone, are the steps' inputs."""

from __future__ import annotations

import copy
import functools
import math
import zlib
from dataclasses import replace
from typing import Mapping

import numpy

from palladion import expr as X
from palladion.rig import breath, feels, looks, people
from palladion.rig.pose import Pose, Way, _slopes, act
from palladion.rig.spring import Spring

from . import arms, draft, files, going, laid, leaning, limbs, riding, sheet, standing, tears, walking
from . import turns as T
from .card import Card, add
from .tape import np, plainly
from .words import BODY, CURLS, HANDS, HANGING, RAISED, SIDED, WHOLE, Follows, Goal, SolidControls, face_of, look_anew

_D = math.pi / 180
#: How far an eye goes from straight ahead, in degrees, before the head has to help: aside, up, down. A card may say its own.
REACH = 32, 22, 34
#: How long a change takes at most unless an act says otherwise, and how much later than the eyes each part comes.
WITHIN = {"eyes": .16, "brows": .30, "mouth": .42, "face": .30, "head": .60, "neck": .60, "chest": .75, "hips": .85, "hands": .60, ...: .60}
OVERLAP = {"eyes": 0.0, "brows": .08, "mouth": .15, "head": .14, "neck": .14, "hands": .10}
#: What gives a hand weight: by how many seconds the body is ahead of it, how much of its way shoulder and chest go along, how far it bows upward (seconds squared
#: a metre, for the square of its pace) and how far it hangs back at the wrist (radians for each length of the arm a second).
LEADS, GOES, LIFTS, TRAILS, WEIGHT = .17, .08, .02, .13, .16
#: How far who sits down or stands up leans forward on the way, chest and hips, in radians: it keeps the weight over the feet.
BOWS = .42, .20
#: How far the chest sinks as its seat stops one who sits down, in radians, and for how long it leans on after that and bows before it rises, as shares of the way or in seconds.
SINKS, COMES_UP, BOWS_FIRST = .11, .5, .22
#: How one gets ready to stand up: it breathes in and its shoulders come up as its hands press on its legs, and a foot is drawn back under it. When that begins and is there, in seconds before
#: it leans; how high the shoulders and the chest come, in radians, and how far back and up the foot goes, in legs; and when that one stands beside the other again, after it has risen.
READIES, PRESSES, DRAWN, HOME = (.50, .10), (.15, .045), (.13, .028), (.04, .42)
#: How far off what the body leans on a hand hangs, its wrist, in legs.
HAND_THICK = .065
#: How far before its joint a hand has a wrist that it goes round, as a share of the forearm.
ABOVE_A_WRIST = .14
#: How far a head turns on its neck, in radians, and how much of the tilt it takes back that it would have by turning on a body that leans.
TURNS, LEVEL = 1.3, .8
#: Which way a left elbow goes out in the chest's own ways, behind it and down; the other way, for an arm that goes along that; and how far across the arm the first is, at which the second begins to
#: count and counts wholly.
ELBOW, ELBOW_BOTH = numpy.array([(.55, .50, -.75), (.55, -.10, -.80)]), (.5, .15)
#: How far it nods down and up at most for a look; and from how far round to its back it gives up more and more to look there, and where it does wholly: as it
#: walks, and as it stands and all of it can come round.
NODS_TO, BEHIND, BEHIND_IT = (.85, .8), (2.35, 2.95), (3.05, 3.14)
#: A look that begins from this far aside on has a side: it goes round that way, on past its back until there, and back the other way until there. One without gives up
#: what comes by its back between these, since the other way round is as near there.
HAS_A_SIDE, ON_ROUND, BACK_ROUND, EITHER_WAY = 2.4, (3.5, .38), (1.8, .4), (2.45, .6)
#: So near its own feet, in legs, a thing is for which it stays as it stands, since a step round would go into that, and from where on none is; and how far its hips then turn at most.
AT_ITS_HEELS, STAYS_PUT = (.45, .85), .2
#: How the chest comes along with any look aside: `a x x / (x + b)`, next to nothing of a glance, a third of the way of a look at somebody beside one.
ALONG = .55, .45
#: Of one who walks and looks back over its shoulder, whose feet go on: how much of the hips' way the chest goes for them, and how much they go themselves.
OVER_ITS_SHOULDER = .50, .22
#: How far a head is turned on its shoulders before the chest gives way to it, whatever that is doing, and how much of what is more than that it takes.
WRY = 1.02, .55
#: What of a turn that is more than a head's own the trunk takes: from what angle on, in radians, and by how much of each further one, the chest, and the hips of one
#: that stands with its feet free to turn on their balls.
COMES = (.85, .18), (.92, .68)
#: The same of one who stands, whose neck does it: how much of any look, from what angle on, in radians, and how much of each further one, the chest on its hips, and the hips. Of 20,000 moments of people who stand and look about in CMU's
#: recordings the head is up to 57 degrees round on the chest; with the head 60 and 90 degrees round from the feet the chest is 13 and 35 round, the hips 6 and 15.
STANDS_AND_LOOKS = (.08, 1.0, .38), (.07, 1.25, .42)
#: How the feet go with hips that turn: from what angle on and how much of it, the foot behind, which turns on its ball, and the one that it turns to; and how far the heel comes up.
PIVOTS, HEEL = ((.10, .85), (.35, .55)), .75
#: From how far round, in radians, and over how much more, it takes a step instead: the foot that it turns to is lifted and goes round the other one, as far as the hips turn and
#: `ONE_FOOT` at most. What is left of the turn the foot behind goes round that one, in a second step; of how small a rest it is none. How much of the hips' turn each is turned by at last.
STEPS, ONE_FOOT, SECOND, ROUND = (.62, .20), .72, (.06, .16), .92
#: What share of a turn each of the two steps takes, how much sooner than its middle the first one is, and what share the weight takes to go to the other foot for it and back.
ONE_STEP, FIRST_STEP, ONE_OVER = .42, .21, .58
#: How high a foot is lifted for that at most, in legs, how far its tip hangs, in radians, how far the hips go over the foot that stays and how far down.
STEP_UP, TIP_HANGS, OVER_IT, DOWN_FOR_IT = .095, .38, .66, .022
#: How far a body leans against a limb of its own that swings out from where it hangs, for one as long as its legs, as a share of that; and how much of that its head takes back.
AGAINST, UPRIGHT = .11, .6
#: From how far down, in legs, and over how much more, a hand that hangs lies on the knee of one who squats.
ON_KNEE = .32, .34
#: How an arm that hangs comes after its body, and a limb of a figure's own.
ARM_SWINGS, LIMB_SWINGS = Spring(.95, .32, limit=.45, inertia=1.5), Spring(.80, .32, limit=.60, inertia=2.0)
#: How much further a head comes round, as a share of its share, to a thing that it goes on looking at, and in how many seconds: at first a look is the eyes'.
STAYS_ON, STAYS_IN = .5, 1.4
#: From how far round, in radians, no head goes on to what it goes on looking at, and within how much less it does so less and less.
IN_THE_CORNER = 2.1, .9
#: A look lets go of what comes so near to one's own head, by how far its mouth is from between the eyes, wholly and at all, beside it, behind it or on top of it: from how far round on, and within how much more (`Figure._in_sight`). Nobody turns after what he holds to his ear.
AT_ONES_HEAD, OUT_OF_SIGHT = (2.0, 2.8), (.15, .4)
#: How far from the eyes, by how far the mouth is from them, a thing is for which no head nods, and from where on one does: over a cup at one's own lips one looks with the eyes alone.
AT_LIPS = 1.6, 2.8
#: How much shorter than it hangs an arm is that is held in, and where the hand goes then: forward and out, in arms.
HELD_IN = .11, .08, .02
#: What a body does for the force that its hands put on something, 1 as hard as it can: hips and chest nod, in radians, and the hips go forward and up, in legs, as it pushes ahead, pulls to itself, lifts and presses down; how far the hips go aside
#: with it; how far a hand's own shoulder comes forward and up, and how far the chest turns and tilts for one hand alone, in radians.
WORK = {"hips": (-.17, .10, -.14, -.07), "chest": (-.12, .05, -.05, -.17), "ahead": (.12, -.17, -.04, .02), "up": (-.05, -.11, -.13, -.05), "aside": .09, "shoulder": (.18, .16), "one hand": .16}
#: From how hard it works ahead or back it sets a foot for that; and how far, how high on its way, in legs, and how far the heel of one that is behind comes up, in radians.
BRACES, BRACE = .35, (.30, .07, .35)
#: What a start does at its most: head, chest and hips nod and the shoulders come up, in radians; how far the knees give and the hips go back, so that the head stays over them, in legs; how far a hand that is held up in the air jerks
#: up, in arms; how far fingers open, as a share of a fist; and how a hand that hangs comes up: by how much of its arm that is shorter, forward and out, in arms.
START = {"head": -.21, "chest": -.13, "hips": -.06, "shoulders": .34, "knees": .036, "back": .045, "held": .06, "fingers": .28, "hangs": (.15, .20, .03)}
#: What the body does for a hand that is to be further away than its arm is long: from how many lengths of the arm on, more if it is not its wrist but the hand itself that is to be there, as far as the place
#: is not much further than that, from where on and within how many, and so of what lies straight ahead, for which the trunk comes along by itself (`COMES_ALONG`), and how much sooner of what is right above or below, for which that does nothing; how much it leans for each length of the trunk
#: that it lacks ahead and below, how far at most, in radians, how much of that the hips take, how far the hips go down and how far they go over the feet or back, in lengths of a leg.
BEYOND, LEANS, LEANS_MOST, BY_HIPS, SQUATS, OVER_FEET = (1.02, 1.30, .35, .12, .09), (.80, .72), 1.45, .52, .76, .20
#: From how far away on, by its arm's length from the shoulder as it hangs to the wrist, the trunk comes along with a hand that the arm still reaches, and within how much more; how far the chest turns with that shoulder at most, in radians: it turns
#: first, as far as brings the shoulder where it has to be, and bows for what is left, all of it for two hands that go ahead together. So a figure of any build has its shoulder where people have it and turns and bows as they do
#: (`rig.people.REACHES`). And how much of what chest and shoulder do for any hand, `GOES`, they do ahead.
COMES_ALONG, TURNS_ALONG, GOES_AHEAD = (.95, .06), .6, .2
#: How much of the way from the wrist to what a hand is put there by the arm is longer, as the hand goes on where the arm goes.
GOES_ON = .85
#: How much of its arm a hand has at most that is to be where the body can take it, and how far the body goes for that at last, in arms.
THERE, LAST_STEP = .965, .25
#: How far a heel comes up for that, in radians: as one stretches up, and as one squats, from what share of a leg on.
TIPTOE, SQUATS_ON = .85, (.55, .22)
#: From what share of its length on an arm that is told to go further goes there less and less, and how much longer than it is it gets.
STRETCH = .97, .02
#: What a hand at the face has the body do that it belongs to: the head bows and tilts to it, the chest sinks, the weight goes to the other leg.
LEANS_TO = .09, .07, .05, .8
#: How one stands with its weight on one leg: how far the hips are over it and how much lower, in lengths of a leg, and how they and the chest tilt, in radians.
RESTS = .064, .014, .094, -.118
#: What the body does for a hand that is held up, by how high that is over its shoulder, in arms: from where on and within how much more, first up to its head and then up to where the arm ends; and over which heights the chest stops to
#: bow after the hand as after one lower down.
HIGH, UP_FOR_IT = ((-.45, 1.4), (.5, .55)), (-.15, .5)
#: How far chest and hips tilt away from it then, and bend back, at each of the two, in radians, the chest's with what it has from the hips; and how much of the chest's tilt the head keeps.
#: Read off recordings of 22 people who signal, wave, reach for things and wipe windows, whose feet stand (the CMU Graphics Lab's motion capture), at the upper quartile: a hand held up as if it were meant.
TILTS, ARCHES, HEAD_ALONG = ((.145, .16), (.035, .075)), ((.06, .13), (.015, .055)), .75
#: How much longer a hand takes to a place on its own face, in seconds.
TO_FACE = .22
#: How an arm goes down that was held up, and comes up: how much shorter it is halfway than it would be, how much of its way out from the body it leaves, and how far it goes by the front, in arms; from how
#: high a hand on, in arms over its shoulder, and over how long a way wholly, a lap and the edge of a table lie near each other; and in what share of the time its fingers and wrist have let go.
FOLDS, FOLDS_FROM, FOLDS_OVER, LOOSE = (.30, .85, .28), (-.55, .05), .8, .5
#: Places that a hand is at with its fingers and not with its palm, unless a pose says with what: the palm would cover mouth or eye.
BY_FINGERS = "chin", "left cheek", "right cheek"
#: Which way the bones of a thumb go that lies beside its hand: how far from the way of the fingers, and how far from there to where the palm looks, in radians.
THUMB = (.66, .24), (.45, .24), (.45, .24)
#: From how far up a hand that shows its palm goes on its fingers open, and at how much more they are.
GOES_UP = .25, .5
#: As a place of the head is put on a thing: how readily hips, chest and head turn for it, seen from the neck; how much of the first two is left of who stands on more than two feet; how much of what neck and trunk turn
#: the face doesn't; how readily the hips go over the feet, and down; and by how much of the trunk's length above them they stay where they are as it bows.
BENDS, KEEPS, MOVES, OVER_HIPS = (.25, .6, .15, .2), .6, (.05, .10), .35
#: How high a foot comes that steps from where one word has it to where another does, against how far that is.
STEPS_OVER = .3
#: One with its mouth on the ground that sits or lies down: how far down it is as its head has come up, and from where on it goes to its food again.
FEEDS = .4, .8
#: How much of all that is between the hips and that place is used readily, stretched out, and at most.
STRAINS = .94, .99
#: How long a hand takes at most to what it hits, in seconds.
STRIKES = .20
#: Where a hand is drawn back to before it hits, by its arm's length and from its shoulder: out to its side, to the front, and against the blow; how long before the blow it is there at most; and
#: how far back a pose before has it for none to be put in.
DRAWN_BACK, DRAWN_FOR, IS_BACK = (.66, .46, .46), .24, .12
#: As it is drawn back it goes out to its side first, for a blow harder than this, if there is as much time, so much of its way up with it, and as long before it is there of all that time.
OUT_FIRST = .6, .3, .35, .62
#: A bare hand knocks at a door, taps on a table or pats a back out of its elbow: up to the first of these hardnesses it goes back by the way it came, so many arms far, and from the second on the blow is the whole arm's.
KNOCKS = (.35, .7, .18)
#: How far behind the neck a place of the head is that a hand comes to past the shoulder, and how long before it is there; and where that is, by the arm's length from the shoulder: out, back and up.
AT_NAPE, PAST_IT = (.02, .34), (.34, -.30, .12)
#: And one that goes past its face, from over the head or up there: from how long a way on; within how much of the arm beside the head; and where it passes, as `PAST_IT`.
PAST_FACE = .3, .30, (.42, -.34, .12)
#: How far beside an ear a hand is midway to it, by half the width of the head.
AT_ITS_SIDE = .4
#: How far a tool springs back from what it hit, by the arm's length, and in how many seconds.
SPRINGS = .11, .17
#: How long it may take on its way up for the next blow, which is most of the time between two (CMU's recordings 62_07 to 62_10: .4 to .8 s up, .1 to .2 s down).
GOES_UP_FOR = .9
#: What the rest of the body gives to a blow, back as the hand is drawn back and on as it hits: how far the chest nods, and turns with that shoulder; how far that is raised; how far the hips nod, come up and go down over their feet, the last two in legs; and how long before the blow and after it.
#: Little: in the recordings a head goes down by 1 to 2.5 cm in a blow and a chest nods 1 to 9 degrees, for eyes stay on what is hit.
THROWS = {("chest", "nod"): (.05, -.06), ("chest", "turn"): (.15, -.10), ("shoulder", "up"): (.2, -.05), ("hips", "nod"): (.01, -.02), ("hips", "z"): (.002, -.010)}
THROWN = .70, .24, .50
#: No two blows of a row alike: how hard each of three is before they go round again, the last of all, and how far a hand is drawn back for them by that, with how much further out, in arms.
BLOWS, LAST_BLOW, BLOWS_FROM = (.9, .75, 1.0), 1.3, (.5, (-.03, .04, .0))
#: How much further the small jumps of resting eyes go for each radian that half of what is looked at is wide.
ROAMS = 50.0


def turned(turn, nod, tilt, share=1.0):
    """The rotation that `turn`, `nod` and `tilt` mean, in the figure's own space: it faces -y, its left is x, up is z."""
    a, b, c = (np.atleast_1d(np.asarray(v, float)) * share for v in (turn, nod, tilt))
    return T.about(2, a) @ T.about(0, -b) @ T.about(1, -c)


def _upright(R):
    """Of a rotation what of it goes round what is up: the same heading, and level."""
    c, s = R[:, 0, 0] + R[:, 1, 1], R[:, 1, 0] - R[:, 0, 1]
    far = np.sqrt(c * c + s * s + 1e-18)
    c, s, no = c / far, s / far, 0.0 * c
    return np.stack([np.stack([c, -s, no], -1), np.stack([s, c, no], -1), np.stack([no, no, no + 1.0], -1)], -2)


def toward(d):
    """How far aside and up a direction of the figure's own space lies."""
    return np.arctan2(d[..., 0], -d[..., 1]), np.arctan2(d[..., 2], np.hypot(d[..., 0], d[..., 1]))


class Figure:
    """A figure by its name or its folder: `girl = figures.Figure("rain")`."""

    def __init__(self, name: str, place=(0, 0, 0), facing: float = 0.0):
        self.file = name if isinstance(name, files.Record) else files.opened(name)
        self.name = self.file.name
        self.rig = self.file.rig
        self.card = Card(self.file.says, self.rig.bones)
        c = self.card
        self.reach = [v * _D for v in c.eyes.get("reach", REACH)]
        self.sees = "head" in c.body and ("bone" in c.eyes or {"left", "right"} <= set(c.eyes))
        self.seed = zlib.crc32(self.name.encode())
        self.own_places = {**{n: self._place(v) for n, v in c.places.items()}, **self._sides()}
        heads = {b for b, _ in c.body.get("head", ())}
        self._controls = SolidControls(heads=[n for n, (bone, *_) in c.places.items() if bone and heads & {bone, *limbs.above(bone, self.rig.bones)}], expressions=c.data.get("expressions"), shapes=c.data.get("shapes"), hands=("right", "left") if "hand" in c.body else (), feet=("right foot", "left foot") if "foot" in c.body else (),
            limbs={n: limb.ends for n, limb in c.limbs.items()}, places=self.own_places, own=self.rig.bones,
            words=c.own, has=[*(n for n, lines in c.face.items() if lines or n in c.courses), *(("tearsLeft", "tearsRight") if tears.weeps(c) else ())], fingers=c.fingers, sees=self.sees, key_sides=tuple(c.key_sides.values()),
            aloft=going.aloft_for_good(self.name) if going.never_lands(self) else None)
        self.chains = {n: limbs.Chain(limb, self.rig.bones) for n, limb in limbs.in_turn(c.limbs, self.rig.bones)}
        self._controls.rests = leaning.names(self)
        self._controls.never, self._controls.grounds = c.data.get("never", {}), frozenset(n for n, (bone, *_) in c.places.items() if not bone)
        self.wants: dict = {}  # where each limb was last told to have its end, which may be further than it reaches
        self.stands = self._controls.pose(c.data.get("stands", {}))
        self.keeps_off = ()  # boxes of the scene that its hands go round (`round_box`)
        self.greets_whom = None  # of what an act says and looks at, whom it greets with its face, for one in a scene (`stage.Figure._greets`)
        self._standing(turned(facing, 0, 0)[0], place)

    def _standing(self, A, b):
        """Has it stand so in the scene: `A` its size and turn, `b` its place."""
        self._to_own = numpy.linalg.inv(numpy.asarray(A, float)), numpy.asarray(b, float)

    def _to_scene(self, p, _second=None):
        A, b = self._to_own
        return numpy.linalg.solve(A, p) + b

    def _place(self, v):
        bone, *p = v
        return lambda S, bone=bone, p=np.array(p, float): self._goes(S, bone, p)

    def _faces(self, name, S):
        """Which way a palm looks that lies on a place of her own: into the body, away from where the place looks."""
        bone, *p = self.card.places[name]
        if not bone:  # the floor
            return np.tile([0.0, 0.0, -1.0], (S.n, 1))
        R = S.matrix(bone)[:, :3, :3] @ self.rig.bones[bone]["back"][:3, :3]
        inward = self.rig.bones[bone]["rest"][:3, 3] - np.array(p, float)
        return R @ T.unit(inward * (1, 1, .25))

    def _goes(self, S, bone, p):
        """Where a point of the figure at rest goes with a bone, or stays with none."""
        if not bone:
            return np.repeat(p[None], S.n, 0)
        M = S.matrix(bone) @ self.rig.bones[bone]["back"]
        return M[:, :3, :3] @ p + M[:, :3, 3]

    def _sides(self):
        """The places a hand hangs at by itself."""
        out = {}
        for s in ("left", "right"):
            if "hand" not in self.card.body:
                break
            top, hand = (self.rig.bones[self.card.side(self.card.body[k], s)]["rest"][:3, 3] for k in ("arm", "hand"))
            long, x = np.linalg.norm(hand - top), 1 if s == "left" else -1
            out[f"{s} side"] = lambda S, s=s, x=x, long=long: S.matrix(self.card.side(self.card.body["arm"], s))[:, :3, 3] + long * self._hangs_by(S, x)
        return out

    def _hangs_by(self, S, x):
        """Where a hand hangs, as `_hanging`, by a body that has turned."""
        if "chest" not in self.card.body:
            return self._hanging(x)
        B, h = S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T, self._hanging(x)
        side, ahead = B @ np.array([1.0, 0.0, 0.0]), B @ np.array([0.0, -1.0, 0.0])  # of one that bows or lies one of them stands up, and the other one says it alone
        left = T.unit(np.stack([side[:, 0] - ahead[:, 1] + 1e-3, side[:, 1] + ahead[:, 0], 0.0 * side[:, 0]], 1))
        ahead = np.stack([left[:, 1], -left[:, 0], 0.0 * left[:, 0]], 1)
        return h[0] * left - h[1] * ahead + np.array([0.0, 0.0, 1.0]) * h[2]

    def pose(self, says=None, **more) -> Pose:
        return self._controls.pose(says, None, **more)

    @functools.cached_property
    def legs(self) -> tuple:
        """What it stands on (`walking.py`)."""
        return walking.legs_of(self)

    @property
    def rest(self) -> Pose:
        return self.stands

    # -- from words to the rig -----------------------------------------------------------
    def _drive_numbers(self, values, steps, looks=True, full=lambda v: v):
        """Contributions to the named numbers themselves, before the rig aims eyes and mixes shapes.
        Used on both the rig's arrays and a drawing's scalar expressions."""
        for (part, k), v in steps.items():
            if part == "word":
                key = ("face", ("number", k))
                values[key] = values.get(key, 0.0) + v
        if looks and self.sees:
            if ("gaze", "down") in values:
                b = ("face", ("number", "blink"))
                values[b] = np.maximum(full(values.get(b, 0.0)), values["gaze", "down"])
            for k in "xy":  # a walk may look back at where it is to sit
                if ("eyes", k) in steps:
                    key = ("face", ("number", f"look {k}"))
                    values[key] = values.get(key, 0.0) + steps["eyes", k]

    def said(self, values: Mapping, n: int, looks: bool = True, goes: bool = True, settled: dict | None = None, hung: dict | None = None, feet: dict | None = None) -> dict:
        """What the rig's own controls are told: `values` a number or an array for each control of a pose, over how the figure stands. Those that
        an act adds: how much of the eyes' way and of the head's each thing looked at has, `("gaze", ("eyes", goal))` and `("gaze", ("head",
        goal, share))`, and of the trunk's, `("gaze", ("body", goal, share))`; the lids that fall by it, `("gaze", "down")`; unrest, `("gaze", ("sway", i))` and `("gaze", ("dart", i))`; and where what
        moves is, `("place", (goal, i))`; and what a walk does with its body, `("walk", (part, "turn"))` (`walking.py`). Without `looks` the eyes stay in the head as they are; without what `goes` with its hands, the body does.
        `settled`: is given how what hangs from it lies by itself (`_hangs`), and `hung` how its arms and own limbs do of which nothing is said; `feet`, how far each has gone round with a look, by its leg's name."""
        c, out = self.card, {}
        values = {**self.stands._says, **values}
        feels.given(values)
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n,))  # noqa: E731
        add(out, c.always, full(1.0), n)
        get = lambda part, k: full(values.get((part, k), 0.0))  # noqa: E731
        add(out, c.breath, full(values.get(("face", ("number", "breath")), 0.0)), n)
        for (name, what), v in values.items():  # the rig's own controls, by their own names
            if isinstance(what, tuple) and what[0] in ("shift", "turn", "scale"):
                add(out, [(f"{name}|{dict(shift='location', turn='rotation_euler', scale='scale')[what[0]]}", what[1], 1.0)], full(v) - (what[0] == "scale"), n)
        seat, sits = self._seated(values, n)
        steps = {w: full(v) for (name, w), v in values.items() if name == "walk"}
        for (part, k), v in steps.items():  # wheels and chains that a way of getting along moves (`going.py`)
            if part == "bone":
                bone, _, axis = k.rpartition("|")
                add(out, [(f"{bone}|rotation_euler", "xyz".index(axis), 1.0)], v, n)
        ends, lies = self._goes_down(out, values, steps, n, self._feeds(values, steps, sits, n))
        if ("rides", ("body", 0)) in values:
            values |= {c: values.get(c, 0.0) + v for c, v in riding.in_body(self, values, n, sits, full(steps.get(("held", ""), 0.0))).items()}
        if sits is not None and (round_ := self._goes_round("hips", [(w[1], v) for (name, w), v in values.items() if name == "hips" and isinstance(w, tuple) and w[0] == "on"], sits, values, n)) is not None:
            round_, more = riding.with_seat(round_, sits, n)
            self._turn(out, c.body["hips"], round_)
            values |= {c: values.get(c, 0.0) + v for c, v in more.items()}
        bows, sinks = 0.0, 0.0
        if ("hips", ("bows",)) in values:
            bows, sinks = full(values["hips", ("bows",)]), full(values.get(("hips", ("sinks",)), 0.0))
        elif sits is not None and "foot" in c.body:
            bows = 4 * np.clip(sits, 0.0, 1.0) * (1 - np.clip(sits, 0.0, 1.0))
        if ("hips", ("readies",)) in values:
            values |= {c: values.get(c, 0.0) + v * values["hips", ("readies",)] for c, v in ((("chest", "nod"), PRESSES[1]), *(((f"{h.split(' ')[0]} shoulder", "up"), PRESSES[0]) for h in self._controls.hands))}
        if ("gaze", ("greets", "brows")) in values:
            for part, says in self._greeting.items():
                for w, v in says.items():
                    values[w] = values.get(w, 0.0) + v * values["gaze", ("greets", part)]
        if ("gaze", ("startled", "neck")) in values:
            self._gives_way(values, (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0)))
        if any(name == "chest" and isinstance(w, tuple) and w[0] in ("works", "braces") for name, w in values):
            free = (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0))
            self._works(values, free)
            if ("chest", ("braces",)) in values:
                steps = self._braces({c: full(v) for c, v in values.items() if c == ("chest", ("braces",))}, steps, free)
        step = lambda part, k: steps.get((part, k), 0.0)  # noqa: E731
        at_face = self._at_face(values, n) if goes and "hand" in c.body else None
        rests = 0.0  # who stands has the weight now more on one leg, now on the other
        if ("gaze", ("hips sway", 0)) in values:
            rests = full(values["gaze", ("hips sway", 0)]) * (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0))
        if at_face is not None:
            to_it = LEANS_TO[3] * at_face[1] * (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0))
            rests = rests * (1.0 - np.minimum(np.abs(at_face[1]), 1.0)) - to_it
        if np.ndim(rests):
            rests = rests * (1.0 - lies)
        stirs = [0.0] * 5  # its hips are never quite still while it stands, and those of one who sits only turn a little
        if ("gaze", ("hips stir", 0)) in values:
            walks, sat = 1.0 - steps.get(("held", ""), 0.0), np.clip(sits, 0.0, 1.0) if sits is not None else 0.0
            stirs = [full(values["gaze", ("hips stir", k)]) * walks * (1.0 - sat if k < 2 else 1.0 - .7 * sat) * (1.0 - lies) for k in range(5)]
        for part in ("hips", "chest", "neck"):
            if part in c.body:
                by = np.stack([get(part, "x"), -get(part, "y"), get(part, "z")], 1)
                if part == "hips" and np.ndim(stirs[0]):
                    by = by + self._leg * np.stack([stirs[0], -stirs[1], 0.0 * stirs[0]], 1)
                if part == "hips" and steps:
                    by = by + np.stack([step("hips", k) + 0.0 * by[:, 0] for k in "xyz"], 1)
                sway = [(rests * RESTS[3] if w == "tilt" and part == "chest" else 0.0) + (get("gaze", ("chest sway", k)) if part == "chest" else stirs[2 + k] if part == "hips" else 0.0) + step(part, w) - (bows * BOWS[part == "hips"] + (sinks * SINKS + (LEANS_TO[2] * at_face[0] if at_face is not None else 0.0) if part == "chest" else 0.0) if w == "nod" and part != "neck" else 0.0) for k, w in enumerate(("turn", "nod", "tilt"))]
                self._joint(out, part, *(get(part, k) + s for k, s in zip(("turn", "nod", "tilt"), sway)), by + seat if part == "hips" and sits is not None else by, n)
        against = self._leans_against(out, values, n)
        looks, seen, came, hips = looks and self.sees, {}, 0.0, None
        stands = (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0)) * (1.0 - lies)
        if looks:
            seen, came, hips = self._comes_round(out, np.stack([get("head", k) + step("head", k) for k in ("turn", "nod")], 1), values, n, stands, goes)
        if hips or np.ndim(rests):
            up_ = 1.0 - np.clip(sits, 0.0, 1.0) if sits is not None else 1.0
            steps = self._steps_round(out, [(w, h, up_ * all_) for w, h, all_ in hips or []], stands * get("hips", "turn"), values, steps, rests, feet)
        for s in ("left", "right"):
            up, fore = get(f"{s} shoulder", "up"), get(f"{s} shoulder", "forward")
            if "shoulder" in c.body and (up.any() or fore.any()):
                x = 1 if s == "left" else -1
                self._turn(out, c.side(c.body["shoulder"], s), T.about(1, -x * up) @ T.about(2, -x * fore))
        leans = None
        if goes and "hand" in c.body:
            lent, steps = self._goes_for(out, values, n, sits, steps)
            leans = self._reaches(out, values, n, stands)
            if lent is not None:
                leans = lent if leans is None else leans + lent
        if goes and self._controls.rests:
            lent, steps = leaning.rests(self, out, values, n, sits, steps, False)
            if lent is not None:
                leans = lent if leans is None else leans + lent
        head = np.stack([get("head", k) + step("head", k) + (.6 * sum(BOWS) * bows - .4 * SINKS * sinks if k == "nod" else 0.0) for k in ("turn", "nod", "tilt")], 1)
        if at_face is not None:
            head = head - np.stack([0.0 * at_face[0], LEANS_TO[0] * at_face[0], LEANS_TO[1] * at_face[1]], 1)
        if against is not None:
            head = head - UPRIGHT * against
        if leans is not None:  # its head stays up as well as it can
            head = head - .7 * np.stack([leans[:, 2], -leans[:, 0], -leans[:, 1]], 1)
        if looks:
            head = self._follows(out, head, values, n, seen, came, goes)
        self._drive_numbers(values, steps, looks, full)
        self._head(out, head, n)
        if goes and any(name == "head" and isinstance(w, tuple) and w[0] == "on" for name, w in values):
            steps = self._touches(out, values, n, sits, steps, lies)
        if goes and self._controls.rests:
            _, steps = leaning.rests(self, out, values, n, sits, steps, True)
        if looks:
            for k, v in self._look(out, values, n).items():
                values["face", ("number", k)] = values.get(("face", ("number", k)), 0.0) + v
        weeps = {}
        for name, v in face_of(values, self._controls).items():
            if name in ("tearsLeft", "tearsRight"):
                weeps[name[5:].lower()] = v
            add(out, c.face.get(name, ()), v if np.ndim(v) else full(v), n)
        if weeps and tears.weeps(c):
            tears.run(out, c.body["head"][0][0], weeps, n)
        self._as_turns(out)  # what hangs and where a limb begins go by how the bones above them are turned
        self._hangs(out, values, n, settled, goes)
        ended = self._limbs(out, values, n, sits, steps, hung) if "hand" in c.body or "foot" in c.body else {}
        if self.chains:
            self._others(out, values, n, steps, hung, ends)
        self._fingers(out, values, n, steps, ended)
        self._as_turns(out)
        return {k: v for k, v in out.items() if not k.startswith("_")}

    @functools.cached_property
    def _greeting(self) -> dict:
        """What each part of a greeting (`GREETS`) adds to its controls, as far as it can show that."""
        c, out = self._controls, {}
        for part, says in GREETS.items():
            of = c.pose({n: v for n, v in says.items() if n == "head" and "head" in self.card.body or n in c.shapes and not c.lacks(n, next(iter(v)))})
            out[part] = {w: v - (isinstance(w[1], tuple) and w[1][0] == "drawing" and w[1][1] == c.drawings[w[0]][0]) for w, v in of.items()}
        return out

    def _gives_way(self, values, stands) -> None:
        """Adds to `values` what the body does of itself as something startles it: shoulders up, head and chest down, knees loose as far as it `stands` on them, hands up and open."""
        neck, trunk, hands = (values["gaze", ("startled", k)] for k in ("neck", "trunk", "hands"))
        more = {("head", "nod"): neck * START["head"], ("chest", "nod"): trunk * START["chest"], ("hips", "nod"): trunk * START["hips"] * stands}
        if self.legs:
            more["hips", "z"], more["hips", "y"] = -trunk * START["knees"] * self._leg * stands, -trunk * START["back"] * self._leg * stands
        for s in {h.split(" ")[0]: None for h in self._controls.hands}:
            more |= {(f"{s} shoulder", "up"): neck * START["shoulders"], (f"{s} shoulder", "forward"): neck * .4 * START["shoulders"], ("gaze", ("hand sway", s, 2)): hands * START["held"]}
            more |= {("gaze", ("finger unrest", s, k)): -hands * START["fingers"] for k in range(4)}
        for c, v in more.items():
            values[c] = values.get(c, 0.0) + v

    def _works(self, values, stands) -> None:
        """Adds to `values` what the body does for the force that its hands put on something, `("chest", ("works", hand, i))` to its left, forward and up (`WORK`): it goes that way itself, hips first and the trunk after; who pulls
        sits back into it, who presses comes over his hands, who lifts goes into the knees."""
        over = lambda v: (v + np.sqrt(v * v + .01) - .1) / 2  # noqa: E731
        at_work = dict.fromkeys([*self._controls.hands, *(w[1] for name, w in values if name == "chest" and isinstance(w, tuple) and w[0] == "works")])
        force = {h: [values.get(("chest", ("works", h, i)), 0.0) for i in range(3)] for h in at_work}
        left, ahead, up = (sum(f[i] for f in force.values()) for i in range(3))
        push, pull, lift, down = over(ahead), over(-ahead), over(up), over(-up)
        by = lambda k: sum(w * v for w, v in zip(WORK[k], (push, pull, lift, down)))  # noqa: E731
        more = {("hips", "nod"): by("hips"), ("chest", "nod"): by("chest")}
        if self.legs:
            more |= {("hips", "x"): stands * self._leg * WORK["aside"] * left, ("hips", "y"): stands * self._leg * by("ahead"), ("hips", "z"): stands * self._leg * by("up")}
        for h, (_, f, u) in force.items():
            if h not in self._controls.hands:
                continue
            side = h.split(" ")[0]
            x = 1.0 if side == "left" else -1.0
            more |= {(f"{side} shoulder", "up"): WORK["shoulder"][1] * u, (f"{side} shoulder", "forward"): WORK["shoulder"][0] * f}
            for k, v in (("turn", -x * f), ("tilt", x * u)):
                more["chest", k] = more.get(("chest", k), 0.0) + WORK["one hand"] * v
        for c, v in more.items():
            values[c] = values.get(c, 0.0) + v

    def _braces(self, values, steps, stands) -> dict:
        """The feet of one who puts his weight behind what his hands do (`("chest", ("braces",))`): one step back from what he pushes, forward from what he pulls at, as steps on top of a walk's."""
        legs = [x for x in self.legs if x.name in self._controls.feet]
        if len(legs) != 2:
            return steps
        by, steps = values["chest", ("braces",)], dict(steps)
        much, x, heel = np.sqrt(by * by + 1e-8), legs[self.seed % 2], BRACE[2] * over_zero(by)
        ball = np.array([0.0, -x.ball, x.low - float(x.end[2])])
        at = ball - np.einsum("nij,j->ni", turned(0.0 * heel, -heel, 0.0 * heel), ball)
        for k, v in {"y": BRACE[0] * self._leg * by + at[:, 1], "z": BRACE[1] * self._leg * 4 * much * (1.0 - much) + at[:, 2], "nod": -heel, "toes": heel}.items():
            steps[x.name, k] = steps.get((x.name, k), 0.0) + stands * v
        return steps

    def _leans_against(self, out, values, n):
        """Has the trunk lean away from heavy limbs of its own as those swing out from where they hang; by how much, `turn`, `nod` and `tilt`."""
        lean = None
        for name, chain in self.chains.items():
            if "chest" in self.card.body and not chain.limb.stands and name in self.swinging and ("hangs", (name, 0, 0)) in values:
                x, y = (np.broadcast_to(np.asarray(values["hangs", (name, 0, k)], float), (n,)) for k in (0, 1))
                heavy = AGAINST * min(self.swinging[name][1] / self._leg, 1.5) ** 2
                more = heavy * np.stack([0.0 * x, -y, x], 1)
                lean = more if lean is None else lean + more
        if lean is not None:
            self._joint(out, "chest", *(lean[:, k] for k in range(3)), np.zeros((n, 3)), n)
        return lean

    def _at_face(self, values, n):
        """How much of its hands is at a place of its head, and how much more of the left one than of the right."""
        both, more = 0.0, 0.0
        heads = {b for b, _ in self.card.body.get("head", ())}
        for (name, w), v in values.items():
            if name in self._controls.hands and isinstance(w, tuple) and w[0] == "on" and isinstance(w[1].at, str) and (place := self.card.places.get(w[1].at)) is not None and place[0] in heads:
                v = np.broadcast_to(np.asarray(v, float), (n,))
                both, more = both + v, more + (v if name.startswith("left") else -v)
        return None if not np.ndim(both) else (np.clip(both, 0.0, 1.0), more)

    def _so_far(self, out, n):
        """The rig as what is told till now has it, a word that turns a bone by angles too: a limb or what hangs comes after the bone that a word has turned."""
        self._as_turns(out := dict(out))
        return self.rig(out, n)

    def on_the_way(self, out: dict, far) -> dict:
        """What the rig's controls are told (`said`), `far` of the way there from its rest, 0 to 1: each bone goes in what its parent has, so limbs keep their length.
        In no pose are they where they were as its meshes were made, and its clothes begin there."""
        way = {}
        for at, v in out.items():
            bone, what = at.split("|", 1)
            if what == "rotation_quaternion":
                v = v * np.where(v[:, :1] < 0, -1.0, 1.0)
                way[at] = T.unit(np.array([1.0, 0.0, 0.0, 0.0]) * (1.0 - far) + v * far)
            elif what == "prop:rot_mode":  # which of its turns is meant
                way[at] = v
            else:
                rest = 1.0 if what == "scale" else self.rig.bones[bone]["props"].get(what[5:], 0.0) if what.startswith("prop:") else 0.0
                way[at] = rest * (1.0 - far) + v * far
        return way

    def _as_turns(self, out):
        """A bone that the rig turns by a quaternion, or that something here has turned by one, reads no angles: what a word or its own name tells it in
        angles goes on top."""
        for at in [k for k in out if k.endswith("|rotation_euler")]:
            bone = at.rpartition("|")[0]
            q, b = out.get(f"{bone}|rotation_quaternion"), self.rig.bones[bone]
            if q is not None or b["mode"] == "QUATERNION" and "rot_mode" not in b["props"]:
                R = T.from_euler(out.pop(at), "XYZ")
                out[f"{bone}|rotation_quaternion"] = T.to_quat(R if q is None else T.from_quat(q) @ R)

    def _hangs(self, out, values, n, settled, goes=True):
        """How what hangs from it lies, a ponytail, a scarf's end. Bone after bone gives way toward the ground by a share of what it is short of that,
        and keeps out of what it hangs before, the head, the back. As far as `("hangs", (its name, i, axis))` says, bone i is thrown aside from there
        (`stage.Figure._swung`). `settled` is given where each bone begins and its way before it is thrown."""
        B, S = self.rig.bones, None
        down = np.array([[0.0, 0.0, -1.0]])
        for name, of in self.card.hangs.items():
            if S is None:
                S = self._so_far(out, n)
                leant = leaning.keeps_off(self, values, S, n) if goes and self._controls.rests else []
            above = B[of["bones"][0]]["parent"]
            starts, last = [B[b]["rest"][:3, 3] for b in of["bones"]], B[of["bones"][-1]]
            spans = np.diff(np.array([*starts, of.get("to", starts[-1] + last["rest"][:3, 1] * last["length"])], float), axis=0)  # each goes to where the next begins
            longs = [float(np.linalg.norm(v)) for v in spans]
            ways = [v / long for v, long in zip(spans, longs)]
            C = S.matrix(above) @ B[above]["back"]
            R, first = C[:, :3, :3], C[:, :3, :3] @ starts[0] + C[:, :3, 3]
            tips = [*starts[1:], starts[-1] + spans[-1]]
            keeps = [(self._goes(S, bone, np.array(at, float)), [min(r, float(np.linalg.norm(p - at)) - .01) for p in tips]) for bone, *at, r in of.get("before", ())]  # and no further out than it was made
            used = 1 - of.get("falls", 1.0)
            rests = []  # what it lies on, as it does at rest: where each bone ends there, and which way is out of the body
            if "on" in of:
                M, mid = S.matrix(of["on"]) @ B[of["on"]]["back"], B[of["on"]]["rest"][:3, 3]
                ends = np.array(tips, float)
                rests = [(np.einsum("nij,j->ni", M[:, :3, :3], e) + M[:, :3, 3], np.einsum("nij,j->ni", M[:, :3, :3], v / np.linalg.norm(v))) for e in ends for v in [(e - mid) * (1, 1, 0)]]

            def lies(thrown):
                """Where each bone begins, how it is turned and which way it goes."""
                at, O, rows = first, R, []
                for i, gives in enumerate(of["gives"]):
                    if i:
                        at = at + O @ (starts[i] - starts[i - 1])
                    way = O @ ways[i]
                    pull = _turn_to(way, down)
                    if used:  # so much of it was in it already as the figure was made
                        pull = pull - used * (R @ _turn_to(ways[i][None], down)[0])
                    by = _rolled(gives * pull)
                    if thrown is not None:
                        aside = np.stack([np.broadcast_to(np.asarray(thrown(i, k) - (thrown(i - 1, k) if i else 0.0), float), (n,)) for k in range(3)], 1)  # it goes along with the bone before it
                        by = _rolled(np.cross((by @ way[:, :, None])[:, :, 0], aside)) @ by
                    now = (by @ way[:, :, None])[:, :, 0]
                    for c, r in keeps if i else ():
                        off = at + longs[i] * now - c
                        far = np.sqrt((off * off).sum(-1) + 1e-9)
                        deep = r[i] - far
                        deep = .5 * (deep + np.sqrt(deep * deep + 1e-4))
                        now = T.unit(longs[i] * now + (deep / far)[:, None] * off)
                    for by_ in leant:  # what it leans on is behind it too
                        now = T.unit(longs[i] * now + by_(at + longs[i] * now, .02 * self._leg))
                    if rests:
                        p, out_ = rests[i]
                        deep = ((p - at - longs[i] * now) * out_).sum(-1)
                        deep = .5 * (deep + np.sqrt(deep * deep + 2e-7))
                        more = 3 * deep / (1 + 3 * deep / (.10 * longs[i]))  # what it is on bends too, and comes out where it is pressed
                        now = T.unit(longs[i] * now + (deep + more)[:, None] * out_)
                    if rests or leant or i and keeps:
                        by = _rolled(_turn_to(way, now))
                    O = by @ O
                    rows.append((at, O, now))
                return rows

            hung = lies(None)
            if settled is not None:
                settled |= {f"{name}, {i}": np.concatenate([at, way], 1) for i, (at, _, way) in enumerate(hung)}
            if ("hangs", (name, 0, 0)) in values:
                hung = lies(lambda i, k: values["hangs", (name, i, k)])
            before, thick, at, W, free = R, self._round_as(name) if "breast" in self.card.places else None, first, R, R
            behind = np.einsum("nij,j->ni", R, tips[-1] - starts[0]) * np.array([1.0, 1.0, 0.0]) / sum(longs)
            for i, (bone, (_, O, _)) in enumerate(zip(of["bones"], hung)):
                by, before = np.einsum("nji,njk->nik", before, O), O
                if thick is not None:  # one that lies has its tail along the ground, and not in it as that swings; each bone comes up by itself and doesn't throw up those after it
                    F, e, q = B[bone]["rest"][:3, :3], out.get(f"{bone}|rotation_euler"), out.get(f"{bone}|rotation_quaternion")
                    at = at + W @ (starts[i] - starts[i - 1]) if i else at
                    told, own = np.eye(3)[None] if q is None else F @ T.from_quat(q) @ F.T, np.eye(3)[None] if e is None else F @ T.from_euler(e, "XYZ") @ F.T
                    free = free @ told @ by @ own
                    now = free @ ways[i]
                    z = np.minimum(np.maximum((self.card.ground + thick[i] - at[:, 2]) / longs[i], now[:, 2]), .99)
                    flat = now * np.array([1.0, 1.0, 0.0]) + 1.5 * (z - now[:, 2])[:, None] * behind  # and backward, also one that hung straight down
                    flat = flat * (np.sqrt(1.0 - z * z) / np.sqrt((flat * flat).sum(-1) + 1e-8))[:, None]
                    V = _rolled(_turn_to(now, T.unit(flat + z[:, None] * np.array([0.0, 0.0, 1.0])))) @ free
                    by, W = np.einsum("nji,njk->nik", W @ told, V) @ np.swapaxes(own, 1, 2), V
                self._turn(out, bone, by)

    @functools.lru_cache(None)
    def _round_as(self, name) -> list:
        """How high over the ground each bone's end is of what hangs, as its skin lies on that: as far as the skin goes from it about there, but for single hairs; none higher than it is at rest."""
        of, out = self.card.hangs[name], []
        starts = [numpy.asarray(self.rig.bones[b]["rest"], float)[:3, 3] for b in of["bones"]]
        ends = [*starts[1:], numpy.asarray(of.get("to", starts[-1]), float)]
        for a, b in zip(starts, ends):
            v = b - a
            on = (self.points - b) @ v / max(float(v @ v), 1e-12)
            off = numpy.linalg.norm(self.points - b - on[:, None] * v, axis=1)
            near = off[(numpy.abs(on) < .5) & (off < .8 * numpy.linalg.norm(v))]
            out.append(min(float(numpy.quantile(near, .7)) if len(near) else 0.0, max(float(b[2]) - self.card.ground, 0.0)))
        return out

    def _turn(self, out, bone, R):
        """Turns a bone by a rotation told in the figure's space as it is at rest, over what it is told in its own channels."""
        B = self.rig.bones[bone]["rest"][:3, :3]
        local = B.T @ R @ B
        e = out.pop(f"{bone}|rotation_euler", None)
        if e is not None:
            local = local @ T.from_euler(e, "XYZ")
        q = out.get(f"{bone}|rotation_quaternion")
        out[f"{bone}|rotation_quaternion"] = T.to_quat(local if q is None else T.from_quat(q) @ local)
        if "rot_mode" in self.rig.bones[bone]["props"]:
            out[f"{bone}|prop:rot_mode"] = np.zeros(len(local))

    def _shift(self, out, bone, by):
        at = f"{bone}|location"
        out[at] = out.get(at, 0.0) + by @ self.rig.bones[bone]["rest"][:3, :3]

    def _joint(self, out, part, turn, nod, tilt, by, n):
        if turn.any() or nod.any() or tilt.any():
            for bone, share in self.card.shares[part]:
                self._turn(out, bone, turned(turn, nod, tilt, share))
        if by.any():
            self._shift(out, self.card.body[part], by)

    def _head(self, out, head, n):
        for bone, share in self.card.body.get("head", ()):
            self._turn(out, bone, turned(*head.T, share))

    @functools.cached_property
    def _bows(self) -> list:
        """What goes along as a place of the head is put somewhere, from the hips up: each bone, how readily it turns, and how far it does at most."""
        c, B, rows = self.card, self.rig.bones, {}
        few = len(self.legs) <= 2
        for part, gives, most in ("hips", BENDS[0], 1.2), ("chest", BENDS[1], .75), ("neck", 1.0, .9), ("head", 1.0, .9):
            for bone, share in c.shares.get(part, ()):
                was = rows.get(bone, (0.0, 0.0))
                gives_ = gives if part == "neck" else BENDS[2] if part == "head" else gives * (1.0 if few else BENDS[3])
                rows[bone] = was[0] + gives_ * share, max(was[1], most * share, .4)
        parts = {bone: k for k, part in reversed([*enumerate(("hips", "chest", "neck", "head"))]) for bone, _ in c.shares.get(part, ())}
        return sorted(((bone, *v) for bone, v in rows.items()), key=lambda r: (parts[r[0]], len(limbs.above(r[0], B))))  # a rig's own controls need not hang from one another

    def _touches(self, out, values, n, sits, steps, lies=0.0):
        """Has a place of the head on something of the scene, as far as neck and trunk reach: they bend for it, the hips go back over the feet and down for what is low. The way the face looks
        comes along with them by a part alone. How the steps are comes back: feet stay."""
        goals = [(w[1], w[2], np.clip(np.asarray(v, float) * np.ones(n), 0.0, 1.0)) for (name, w), v in values.items() if name == "head" and isinstance(w, tuple) and w[0] == "on"]
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n,))  # noqa: E731
        free = (1.0 - steps.get(("held", ""), 0.0)) * np.ones(n)  # who walks gets there first
        rows, B, C = self._bows, self.rig.bones, self.card
        hips, feet = C.body.get("hips"), "foot" in C.body or any(x.limb.stands for x in self.chains.values())
        stands = ((1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0)) * (1.0 - lies) if feet else 0.0) * np.ones(n)
        turn = lambda R, v: np.einsum("nij,nj->ni", R, v)  # noqa: E731
        back = lambda R, v: np.einsum("nji,nj->ni", R, v)  # noqa: E731
        up, level = np.array([0.0, 0.0, 1.0]), np.array([1.0, 1.0, 0.0])
        trunk = {b for part in ("hips", "chest") for b, _ in C.shares.get(part, ())}
        # Of one with its breast near the ground that stays over it: what the trunk may not do for the head the neck does, or nothing.
        under = [(j, name) for name in ("breast", "belly") for j, (b, *_) in enumerate(rows) if name in C.places and b == C.places[name][0]] if "breast" in C.places else []
        may, food = 1.0, float(C.places["food"][3]) if "food" in C.places else None
        for again in range(2):  # what the rig does with its bones is not all told by where they begin
            S = self._so_far(out, n)
            at = [S.matrix(bone)[:, :3, 3] for bone, *_ in rows]
            total = np.maximum(sum(v for *_, v in goals), 1.0)
            tip, wants = 0.0, 0.0
            reach = sum((np.sqrt(((b - a) ** 2).sum(-1) + 1e-12) for a, b in zip(at, at[1:])), 0.0 * np.ones(n))
            places = [self.own_places[part](S) for _, part, _ in goals]
            for p, (*_, v) in zip(places, goals):
                tip = tip + (v / np.maximum(sum(v for *_, v in goals), 1e-6))[:, None] * p
            reach = reach + np.sqrt(((places[0] - at[-1]) ** 2).sum(-1) + 1e-12)
            for p, (g, _, v) in zip(places, goals):
                by = np.stack([full(values.get(("head", ("by", g, i)), 0.0)) for i in range(3)], 1)
                half = np.stack([full(values.get(("head", ("half", g, i)), 0.0)) for i in range(3)], 1)
                d = self.where(g, S, values) + by - p
                if food is not None:  # no lower than its mouth is with its face on the ground
                    z = p[:, 2] + d[:, 2]
                    d = d + up * (np.maximum(food - z, 0.0) * np.clip((z + food - 2 * C.ground) / max(food - C.ground, 1e-6), 0.0, 1.0))[:, None]
                far = np.sqrt((d * d).sum(-1) + 1e-12)
                d = d - np.sqrt(((d * half) ** 2).sum(-1) + 1e-12)[:, None] * d / (far * far)[:, None]  # to the side of a thing that it comes from
                way = p + d - at[0]  # as far as it reaches from where it bends, and not for what is across the room
                far = np.sqrt((way * way).sum(-1) + 1e-12)
                near = 1.0 - np.clip(far / reach - 1.3, 0.0, 1.0)
                x, room = np.maximum(far / reach - STRAINS[0], 0.0), STRAINS[1] - STRAINS[0]
                way = way * ((np.minimum(far, STRAINS[0] * reach) + reach * room * (1.0 - np.exp(-x / room))) / far)[:, None]
                wants = wants + (v / total * free * near * near * (3 - 2 * near))[:, None] * (at[0] + way - p)
            tall = np.sqrt(((at[-1] - at[0]) ** 2).sum(-1) + 1e-12)[:, None] if hips == rows[0][0] else 0.0
            over = OVER_HIPS * stands[:, None] * tall  # it turns there about what is above its hips, so that these go back
            turns, moved, whole = [np.zeros((n, 3)) for _ in rows], np.zeros((n, 3)), None
            low_, now = [self.own_places[name](S) for _, name in under], {}

            def hips_by(R):
                """Where the hips go: over the feet as the trunk bows, and lower as they are not above them any longer."""
                by = moved + (up * over - turn(R, up * over)) * level
                return by - (stands * ((by * level) ** 2).sum(-1) / (2 * self._leg))[:, None] * up if feet else by

            rounds = 3 if again else 6
            for k in range(rounds + 1):
                G, p, comes, ways, joints = np.repeat(np.eye(3)[None], n, 0), at[0], 0.0, [], []
                for j in range(len(rows)):
                    if j:
                        p = p + turn(G, at[j] - at[j - 1])
                    ways.append(G)
                    joints.append(p)
                    by = turns[j] if j + 1 < len(rows) or again else turns[j] - KEEPS * comes
                    R = _rolled(by)
                    if not j and hips == rows[0][0]:
                        p = p + hips_by(R)
                    comes, G = comes + by, G @ R
                    now |= {name: (p + turn(G, v - at[j]))[:, 2] for (i, name), v in zip(under, low_) if i == j}
                end = p + turn(G, tip - at[-1])
                if k == rounds:
                    break
                e = (tip + wants - end) / max(rounds - 1 - k, 1)
                gives, M = [], 0.0
                for j, (_, w, most) in enumerate(rows):
                    r = end - joints[j]
                    if j + 1 < len(rows) and not again:
                        r = r - KEEPS * (end - p)
                    if not j and hips == rows[0][0]:
                        r = r - up * over
                    size = (turns[j] * turns[j]).sum(-1) / most ** 2
                    w = w * np.exp(-size * size) * (may if rows[j][0] in trunk else 1.0)
                    gives.append((w[:, None], r))
                    M = M + (w * (r * r).sum(-1))[:, None, None] * np.eye(3) - w[:, None, None] * r[:, :, None] * r[:, None, :]
                size = M[:, 0, 0] + M[:, 1, 1] + M[:, 2, 2]
                whole = size if whole is None else whole
                if hips is not None and feet:
                    leg = self._leg
                    aside, down = ((moved * level) ** 2).sum(-1) / (OVER_FEET * leg) ** 2, (moved[:, 2] / (SQUATS * leg)) ** 2
                    low = .5 - .5 * np.tanh(8 * e[:, 2] / np.sqrt((e * e).sum(-1) + 1e-8))
                    s = (MOVES[0] * whole * stands * np.exp(-aside * aside))[:, None] * level + (MOVES[1] * whole * stands * low * np.exp(-down * down))[:, None] * up
                    M = M + s[:, :, None] * np.eye(3)
                M = M + (.004 * whole + 1e-9)[:, None, None] * np.eye(3)
                x, y, z = M[:, 0], M[:, 1], M[:, 2]
                a, b, c = np.cross(y, z), np.cross(z, x), np.cross(x, y)
                pull = np.stack([(v * e).sum(-1) for v in (a, b, c)], 1) / (x * a).sum(-1)[:, None]
                for j, (w, r) in enumerate(gives):
                    turns[j] = turns[j] + back(ways[j], w * np.cross(r, pull))
                if hips is not None and feet:
                    moved = moved + s * pull
                    moved = moved * level + .5 * (moved[:, 2:] - np.sqrt(moved[:, 2:] ** 2 + 1e-7) + 3.1622776e-4) * up
            for (_, name), v in zip(under, low_):
                was = np.maximum(v[:, 2] - C.ground, 0.0)
                may = np.minimum(may, np.clip(was / np.maximum(was + C.ground - now[name], 1e-6), 0.0, 1.0))
            if under:
                turns, moved = [t * may[:, None] if row[0] in trunk else t for t, row in zip(turns, rows)], moved * may[:, None]
            comes, by_hips = 0.0, 0.0
            for j, (bone, *_) in enumerate(rows):
                by = turns[j] if j + 1 < len(rows) or again else turns[j] - KEEPS * comes
                comes, R = comes + by, _rolled(by)
                if not j and hips == rows[0][0]:
                    by_hips = hips_by(R)
                above = B[bone]["parent"]
                A = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T if above else np.repeat(np.eye(3)[None], n, 0)
                self._turn(out, bone, np.swapaxes(A, 1, 2) @ R @ A)
            if hips is not None and feet:
                self._shift(out, hips, by_hips)
        return {**{(foot, "x"): 0.0 * np.ones(n) for foot in self._controls.feet}, **steps}  # that they stay where they stand is said by their steps

    def _seated(self, values, n):
        """How far the hips are from where they stand by being put somewhere, on top of what is there; and how much of them is."""
        goals = [(w[1], v) for (name, w), v in values.items() if name == "hips" and isinstance(w, tuple) and w[0] == "on"]
        if not goals:
            return 0.0, None
        B, c, by, total = self.rig.bones, self.card, 0.0, 0.0
        if "foot" in c.body:  # what one sits on is under the hips' joints
            hip, foot = (B[c.side(c.body[k], "left")]["rest"][:3, 3] for k in ("leg", "foot"))
            seat = np.array([0.0, float(hip[1]), float(hip[2] - .105 * (hip[2] - foot[2]))])
        else:  # and one without legs is on it with what is lowest under its hips
            seat = np.array([*(float(v) for v in B[c.body["hips"]]["rest"][:2, 3]), self._under(c.body["hips"])])
        for g, v in goals:
            v = np.asarray(v, float) * np.ones(n)
            told = [np.broadcast_to(np.asarray(values.get(("hips", (k, g, i)), 0.0), float), (n,)) for k in ("by", "half") for i in range(3)]
            to = self.where(g, None, values, n)
            near = np.broadcast_to(np.asarray(values.get(("hips", ("near", g)), 0.0), float), (n,))[:, None]  # of a bench, where it stands before it
            room = np.stack([np.maximum(h - .2, 0.0) for h in told[3:5]] + [np.zeros(n)], 1)
            was = [values.get(("hips", ("was", g, 6 + i))) for i in range(3)]  # where that was as it sat down on it
            was = to if all(v is None for v in was) else np.stack([np.broadcast_to(np.asarray(0.0 if v is None else v, float), (n,)) for v in was], 1)
            on = near * np.minimum(np.maximum(seat - was, -room), room) + np.stack([told[0], told[1], told[2] + told[5]], 1)
            if (R := self._goes_round("hips", [(g, v)], v, values, n)) is not None:  # the place that it sits on goes round with the seat, and the hips over that
                over = B[c.body["hips"]]["rest"][:3, 3] - seat
                on = np.einsum("nij,nj->ni", R, on + over) - over
            by = by + v[:, None] * (to + on - seat)
            total = total + v
        return by, total

    @functools.lru_cache(None)
    def _under(self, bone):
        """How high the lowest is, at rest, of what is drawn and goes with a bone more than with any other."""
        low = []
        for name, m in self.file.skins.meshes.items():
            if name in self.card.hidden or bone not in m.meta["groups"]:
                continue
            g, most = m.meta["groups"].index(bone), numpy.zeros(len(m.points))
            numpy.maximum.at(most, m.weight_point, m.weight)
            mine = m.weight_point[(m.weight_group == g) & (m.weight >= most[m.weight_point] - 1e-9)]
            if len(mine):
                low.append(float(m.points[mine][:, 2].min()))
        return min(low, default=float(self.rig.bones[bone]["rest"][2, 3]))

    def _to_wrist(self, limb, values, n):
        """How far from its wrist that is which a hand has put somewhere: how much longer than to its wrist its arm is by that, in metres, where nothing says how the hand is turned, since it goes on as the arm does; the way there,
        where a pose says which way its fingers go and its palm looks, as it does of what it holds; and how it is turned with or about what it is on, which what it is off from that goes along with, None if it isn't."""
        goals = [(w[1], np.asarray(v, float)) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "on"]
        turns = self._goes_round(limb, goals, sum((v for _, v in goals), 0.0 * np.ones(n)), values, n)
        if any((limb, k) in values for k in ("turn", "nod", "tilt")):
            about = turned(*(np.broadcast_to(np.asarray(values.get((limb, k), 0.0), float), (n,)) for k in ("turn", "nod", "tilt")))
            turns = about if turns is None else turns @ about
        told = [np.stack([np.broadcast_to(np.asarray(values.get((limb, (k, i)), 0.0), float), (n,)) for i in range(3)], 1) * (1, -1, 1) for k in ("fingers", "palm")]
        hand, (side, _) = self.hand(limb.split(" ")[0]), limb.split(" ")
        if hand is None:
            arm = float(np.linalg.norm(np.subtract(*(self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand")))))
            return .2 * arm * (1.0 - np.clip(np.asarray(values.get((limb, ("with", "wrist")), 0.0), float) * np.ones(n), 0.0, 1.0)), np.zeros((n, 3)), turns
        known = functools.reduce(lambda a, b: a * b, [np.clip(np.sqrt((v * v).sum(-1) + 1e-12), 0.0, 1.0) for v in told])
        F = _frame(told[0] + (1e-6, 0.0, 0.0), told[1] + (0.0, 0.0, 1e-6))
        F = F if turns is None else turns @ F
        shape, by = self._held(values, limb, n) or {k: np.atleast_2d(np.asarray(v, float)) for k, v in HANDS["relaxed"].items()}, 0.0
        grips = [(w[1], np.asarray(v, float) * np.ones(n)) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "with" and np.any(v)]
        grips.append(("palm", 1.0 - sum((v for _, v in grips), 0.0 * np.ones(n))))
        part = sum(v[:, None] * hand.grip(k, shape) for k, v in grips)
        longer = (1.0 - known) * GOES_ON * np.sqrt((part * part).sum(-1) + 1e-12)
        for g, v in goals:  # not the hand, what is in it goes there
            if (limb, ("held", g, 0)) in values:
                held = np.stack([np.broadcast_to(np.asarray(values[limb, ("held", g, i)], float), (n,)) for i in range(3)], 1) @ hand.frame
                by = by + (v * np.ones(n))[:, None] * (held - np.broadcast_to(np.asarray(values[limb, ("held", g, 3)], float), (n,))[:, None] * part)
        return longer, known[:, None] * np.einsum("nij,nj->ni", F, part + by), turns

    def _wanted(self, S, values, n):
        """Where each hand is to be that is put on something of the scene: from its shoulder, how much of it is, how long the arm is, and how much longer it is by the hand. The body is ahead of the hand."""
        out = {}
        for side in ("left", "right"):
            limb = f"{side} hand"
            goals = [(w[1], v) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "on" and not isinstance(w[1].at, str)]
            if not goals:
                continue
            arm, hand = (self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            first, rows = S.matrix(self.card.side(self.card.body["arm"], side))[:, :3, 3], []
            longer, off, turns = self._to_wrist(limb, values, n)
            for g, v in goals:
                if any(("place", (g, h, "itself")) in values for h in self._controls.hands):
                    continue  # its own other hand: that is within reach, and where it is isn't known yet
                v = np.asarray(v, float) * np.ones(n)
                if (limb, ("rate", g)) in values:
                    v = _sooner(v, values[limb, ("rate", g)])
                by = np.stack([np.broadcast_to(np.asarray(values.get((limb, ("by", g, i)), 0.0), float), (n,)) for i in range(3)], 1)
                by = by if turns is None or isinstance(g.at, str) else np.einsum("nij,nj->ni", turns, by)
                rows.append((np.clip(v, 0.0, 1.0), self.where(g, S, values) + by - first - off))
            if rows:
                out[side] = rows, float(np.linalg.norm(hand - arm)), longer / float(np.linalg.norm(hand - arm))
        return out

    def _goes_for(self, out, values, n, sits, steps):
        """What the whole body does for a hand that is to be where its arm doesn't reach: it leans there from the hips, which go back to keep it over its feet, goes down in
        the knees for what is on the ground, and up on its toes for what is high. How far it leans comes back, and the steps with what the feet do."""
        c = self.card.body
        if not {"chest", "hips", "arm"} <= set(c) or not any(name in self._controls.hands and isinstance(w, tuple) and w[0] == "on" and not isinstance(w[1].at, str) for name, w in values):
            return None, steps
        S = self._so_far(out, n)
        if not (wants := self._wanted(S, values, n)):
            return None, steps
        walks = (1.0 - steps.get(("held", ""), 0.0)) * np.ones(n)  # who walks gets there first
        free = 1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0 * np.ones(n)) if "foot" in c else 0.0 * np.ones(n)
        at = lambda b: S.matrix(b)[:, :3, 3]  # noqa: E731
        first = at(c["hips"]) if "leg" not in c else (at(self.card.side(c["leg"], "left")) + at(self.card.side(c["leg"], "right"))) / 2
        mid, top = at(c["chest"]), (at(self.card.side(c["arm"], "left")) + at(self.card.side(c["arm"], "right"))) / 2
        tall, leg = np.sqrt(((top - first) ** 2).sum(-1)), self._leg
        turn = lambda R, v: np.einsum("nij,nj->ni", R, v)  # noqa: E731
        parts = lambda leans: (_rolled(BY_HIPS * leans), _rolled((1 - BY_HIPS) * leans))  # noqa: E731
        feet = [x for x in self.legs if x.name in self._controls.feet] if "foot" in c else []
        feet = feet if len(feet) == 2 else []

        def does(short):
            """What it does that is so far from where it is to reach, all of it: the trunk's lean, how far the hips go over the feet, how far down, and each foot's heel up."""
            flat = np.sqrt(short[:, 0] ** 2 + short[:, 1] ** 2 + 1e-8)
            way = np.stack([short[:, 0] / flat, (short[:, 1] - 1e-5) / flat, 0.0 * flat], 1)
            down = np.maximum(-short[:, 2], 0.0)
            lean = _up_to((LEANS[0] * flat + (LEANS[1] * free + 1.3 * (1.0 - free)) * down) / tall, LEANS_MOST)
            leans = lean[:, None] * np.stack([-way[:, 1], way[:, 0], 0.0 * flat], 1)
            if "foot" not in c:
                return leans, 0.0 * leans, 0.0 * flat, [], 0.0 * flat
            low, high = parts(leans)
            came = turn(low, mid - first) + turn(low @ high, top - mid) - (top - first)
            hips = short - came
            size = np.sqrt(hips[:, 0] ** 2 + hips[:, 1] ** 2 + 1e-12)
            over = (free * _up_to(size, OVER_FEET * leg) / size)[:, None] * hips * np.array([1.0, 1.0, 0.0])
            deep = _up_to(np.maximum(-hips[:, 2], 0.0) * free, SQUATS * leg)
            up = np.maximum(hips[:, 2] - .7 * flat / (flat + np.maximum(short[:, 2], 0.0) + 1e-3) * np.abs(came[:, 2]), 0.0) * free  # who bends over a thing is lower by that and may be
            out_ = flat / np.sqrt(flat * flat + down * down + (.1 * tall) ** 2)
            on = SQUATS_ON[0] * np.clip((deep / leg - SQUATS_ON[1]) / .4, 0.0, 1.0)
            aside = [1.0 - (.5 - .5 * np.tanh(-6 * out_ * way[:, 0] * (1.0 if x.side == 0 else -1.0))) * np.clip(1.5 * np.abs(way[:, 0]) * out_ - .3, 0.0, .8) for x in feet]  # it is the foot that it leaves
            return leans, over, deep, [_up_to(up / max(x.ball, 1e-3), TIPTOE) * behind + on for x, behind in zip(feet, aside)], np.clip(up / (.02 * leg), 0.0, 1.0)

        all_, much = None, 1e-6
        for rows, long, longer in wants.values():
            by, to = 0.0, sum(v for v, _ in rows)
            for v, p in rows:
                r = np.linalg.norm(p, axis=1)
                over = r / long
                over = over - BEYOND[0] + BEYOND[4] * (p[:, 2] / np.maximum(r, 1e-6)) ** 2 - (BEYOND[3] * (np.maximum(-p[:, 1], 0.0) / np.maximum(r, 1e-6)) ** 2 + longer) * np.exp(-(np.maximum(over - BEYOND[1], 0.0) / BEYOND[2]) ** 2)
                by = by + (v * .5 * long * (over + np.sqrt(over * over + .004)) / np.maximum(r, 1e-6))[:, None] * p
            there = np.clip(to, 0.0, 1.0)  # as far as the hand is on its way to all of them the whole body is: what it does for one that is far off is done bit by bit, not all of it at the last
            by = by / np.maximum(to, 1e-6)[:, None]
            size, (leans, over, deep, heels, rise) = there * np.sqrt((by * by).sum(-1) + 1e-12), does(by * walks[:, None])
            got = [leans, over, deep, *heels, rise]
            got = [size.reshape(-1, *(1,) * (np.ndim(v) - 1)) * there.reshape(-1, *(1,) * (np.ndim(v) - 1)) * v for v in got]
            all_, much = got if all_ is None else [x + y for x, y in zip(all_, got)], much + size
        leans, over, deep, *heels, rise = [v / (much * np.ones(n)).reshape(-1, *(1,) * (np.ndim(v) - 1)) for v in all_]
        low, high = parts(leans)
        for bone, R in ((c["hips"], low), (c["chest"], high)):  # each turned as the scene has it
            above = self.rig.bones[bone]["parent"]
            A = S.matrix(above)[:, :3, :3] @ self.rig.bones[above]["rest"][:3, :3].T if above else np.repeat(np.eye(3)[None], n, 0)
            self._turn(out, bone, np.swapaxes(A, 1, 2) @ R @ A)
        if "foot" in c:
            if feet:
                steps, rises = dict(steps), 0.0
                stands = self._feet_free(values, feet, n)
                for x, heel in zip(feet, heels):
                    heel = stands[x.side] * heel
                    ball = np.array([0.0, -x.ball, x.low - float(x.end[2])])
                    by = ball - np.einsum("nij,j->ni", turned(0.0 * heel, -heel, 0.0 * heel), ball)
                    rises = rises + by / 2
                    for k, v in {"x": by[:, 0], "y": by[:, 1], "z": by[:, 2], "nod": -heel, "toes": heel}.items():
                        steps[x.name, k] = steps.get((x.name, k), 0.0) + v
                over = over + rises * (free * rise)[:, None]
            self._shift(out, c["hips"], over - deep[:, None] * np.array([0.0, 0.0, 1.0]))
        return leans, steps

    def _reaches(self, out, values, n, stands=1.0):
        """What the body does for its hands: shoulder and chest go along wherever a hand goes, and set out before it; and the further away something of the
        scene lies that it is put on, the more they go after it. For a hand that is held up the whole body makes room: chest and hips tilt away from it and bend back,
        the hips as far as it `stands`."""
        S, c, chest, went, high, ahead, ends = None, self.card.body, [], 0.0, [], [], []
        under = c.get("hips", c.get("chest"))
        both_bow = under != c.get("chest")  # hips and chest share a bow
        for side in ("right", "left"):
            limb, x = f"{side} hand", 1 if side == "left" else -1
            goals = [(w[1], v) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "on"]
            if not goals or "chest" not in c:
                continue
            S = self._so_far(out, n) if S is None else S
            arm, hand = (self.rig.bones[self.card.side(c[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            long, first = np.linalg.norm(hand - arm), S.matrix(self.card.side(c["arm"], side))[:, :3, 3]
            B = S.matrix(c["chest"])[:, :3, :3] @ self.rig.bones[c["chest"]]["rest"][:3, :3].T
            hangs = self._hangs_by(S, x)
            total, to, goes, all_, known, end = 0.0 * np.ones(n), 0.0, 0.0, 0.0 * np.ones(n), 0.0 * np.ones(n), 0.0
            longer, off, turns = self._to_wrist(limb, values, n)
            for g, v in goals:
                v = np.asarray(v, float) * np.ones(n)
                if (limb, ("rate", g)) in values:  # the body sets out before the hand is on its way, and is there before it, and goes no farther
                    v = _sooner(v, values[limb, ("rate", g)])
                by = np.stack([np.broadcast_to(np.asarray(values.get((limb, ("by", g, i)), 0.0), float), (n,)) for i in range(3)], 1)
                by = by if turns is None or isinstance(g.at, str) else np.einsum("nij,nj->ni", turns, by)
                p = self.where(g, S, values) + by - first - off
                goes, all_ = goes + v[:, None] * (p / long - hangs), all_ + v
                if not isinstance(g.at, str):
                    total, to = total + v, to + v[:, None] * p
                    if not any(("place", (g, h, "itself")) in values for h in self._controls.hands):  # where its own other hand is isn't known yet
                        known, end = known + v, end + v[:, None] * p
            to = to / np.where(np.abs(total) > 1e-6, total, 1.0)[:, None]
            palm = longer / long  # what the hand is longer than the wrist
            size = np.sqrt((to * to).sum(-1) + 1e-9) / long
            far = size - COMES_ALONG[0] - palm
            after, there = .5 * long * (far + np.sqrt(far * far + COMES_ALONG[1] ** 2)), np.clip(total, 0.0, 1.0)
            after = (there * after / np.sqrt(1 + (after / (.45 * long)) ** 2))[:, None] * T.unit(to + 1e-9 * hangs)
            back_ = (S.matrix(under)[:, :3, :3] @ self.rig.bones[under]["rest"][:3, :3].T)[:, :, 1]
            fore = lambda v, y=back_: (v * y).sum(1, keepdims=True) * y  # what of it lies before it or behind  # noqa: E731
            by = after + GOES * long * (goes - (1 - GOES_AHEAD) * fore(goes))
            went = went + by
            to = to + 0.0 * hangs
            if np.ndim(end):
                ends.append((side, first + end / np.maximum(known, 1e-6)[:, None], np.clip(known, 0.0, 1.0), long * (THERE + palm)))
            much, over = np.clip(total, 0.0, 1.0) * _eased(size, .4, .3) * (1.0 - _eased(size, .98 + palm, .08)), to[:, 2] / long  # who can't reach it goes after it with all it has
            high.append((x, much * _eased(over, *UP_FOR_IT), *(much * _eased(over, *k) for k in HIGH)))
            if "shoulder" in c:  # as an arm is raised the shoulder goes up with it, and forward as it goes out before the body
                at = np.einsum("nji,nj->ni", B, goes + all_[:, None] * hangs)
                out_ = np.minimum((at * at).sum(-1), 1.0)
                up = .24 * out_ * _above(at[:, 2] + .55, .15) - .24 * _above(-.97 * 1.1 + .55, .15)
                protracts = .16 * out_ * _above(-at[:, 1] - .85, .15)
                self._turn(out, self.card.side(c["shoulder"], side), T.about(1, -x * up) @ T.about(2, -x * protracts))
            for part, share in (("shoulder", .4), ("chest", .6)):
                if part in c:
                    bone, above = (self.card.side(c[part], side), c["chest"]) if part == "shoulder" else (c[part], under)
                    r = first - S.matrix(bone)[:, :3, 3]
                    A = S.matrix(above)[:, :3, :3] @ self.rig.bones[above]["rest"][:3, :3].T
                    turn = np.einsum("nji,nj->ni", A, np.cross(r, share * (by - fore(by)))) / np.maximum((r * r).sum(-1, keepdims=True), .02)
                    if part == "chest":  # it turns with that shoulder first, and bows for the rest
                        wide, tall = (np.maximum((r * A[:, :, k]).sum(1) * by_, .1 * long) for k, by_ in ((0, x), (2, 1)))
                        way = -(by * back_).sum(1)
                        if "hips" in c and "foot" in c:
                            way = way * (1.0 - WEIGHT)
                        if "shoulder" in c:
                            way = way - protracts * np.abs(((first - S.matrix(self.card.side(c["shoulder"], side))[:, :3, 3]) * A[:, :, 0]).sum(1))
                        by_turn = way / wide / np.sqrt(1.0 + (way / wide / TURNS_ALONG) ** 2)
                        chest.append(turn + np.stack([0.0 * way, 0.0 * way, -x * by_turn], 1))
                        ahead.append((x * there, way, wide, tall + (np.maximum(((first - S.matrix(under)[:, :3, 3]) * A[:, :, 2]).sum(1), .1 * long) if both_bow else 0.0)))
                    else:
                        self._turn(out, bone, _rolled(turn))
        if S is None:
            return None
        much = [np.sqrt((v * v).sum(-1, keepdims=True) + 1e-12) for v in chest]
        chest = sum(chest) * sum(m * m for m in much) / sum(much) ** 2  # for two hands that go the same way it goes as far as for one
        bows = [np.maximum(way + x * chest[:, 2] * wide, 0.0) / tall for x, way, wide, tall in ahead]  # what the turn leaves
        bows = [v * v / (v + .02) for v in bows]
        bow = sum(v * v for v in bows) / (sum(bows) + 1e-6)
        chest, bow = chest + np.stack([bow, 0.0 * bow, 0.0 * bow], 1), bow if both_bow else 0.0 * bow
        both = lambda k: 1.0 - functools.reduce(lambda a, b: a * b, [1.0 - h[k] for h in high])  # noqa: E731
        aside, arch = ([sum(-h[0] * h[k] for h in high) for k in (2, 3)], [both(2), both(3)])  # two hands up tilt it neither way
        tilt, back = ([sum(w * v for w, v in zip(of[k], by)) for k in (0, 1)] for of, by in ((TILTS, aside), (ARCHES, arch)))
        hips, bow = stands if "hips" in c and "foot" in c else 0.0, np.stack([bow * (1.0 - both(1)), 0.0 * bow, 0.0 * bow], 1)
        chest = chest * np.stack([1.0 - both(1), 1.0 - both(1), 1.0 + 0.0 * back[0]], 1) + np.stack([-(back[0] - hips * back[1]), tilt[0] - hips * tilt[1], 0.0 * back[0]], 1)
        if "hips" in c and "foot" in c:
            self._turn(out, c["hips"], _rolled(np.stack([-hips * back[1], hips * tilt[1], 0.0 * back[1]], 1)))
            self._shift(out, c["hips"], -(self._hips_wide * np.abs(hips * tilt[1]))[:, None] * np.array([0.0, 0.0, 1.0]))  # the leg on that side is no longer than it is
        self._turn(out, c["chest"], _rolled(chest))
        if both_bow:
            self._turn(out, c["hips"], _rolled(bow))
        if "hips" in c and "foot" in c:  # its weight goes after it, over the feet that stay
            self._shift(out, c["hips"], WEIGHT * went * np.array([1.0, 1.0, -.25]))
        if ends:
            self._is_there(out, ends, stands if "foot" in c else 0.0, n)
        return bow + chest * np.stack([1.0 + 0.0 * back[0], 1.0 - HEAD_ALONG * both(1), 1.0 + 0.0 * back[0]], 1)

    def _is_there(self, out, ends, stands, n):
        """What is left for a hand once its body has come along, `(side, where it is to be, how far it is on its way, how far the arm goes)`: the hips go that far as it stands, and the chest bends there as it doesn't.
        What the body does was reckoned as if each of its ways were by itself."""
        S, c = self._so_far(out, n), self.card.body
        firsts = [S.matrix(self.card.side(c["arm"], side))[:, :3, 3] for side, *_ in ends]
        lacks = []
        for first, (_, at, there, long) in zip(firsts, ends):
            far = np.sqrt(((at - first) ** 2).sum(-1) + 1e-9)
            more = np.maximum(far - long, 0.0)
            lacks.append((there * _up_to(more * more / (more + .01 * long), LAST_STEP * long) / far)[:, None] * (at - first))
        sizes = [np.sqrt((v * v).sum(-1, keepdims=True)) for v in lacks]
        lack, first = (sum(w * v for w, v in zip(sizes, of)) / (sum(sizes) + 1e-9) for of in (lacks, firsts))
        if "hips" in c:
            self._shift(out, c["hips"], (stands * np.ones(n))[:, None] * lack * (1.0, 1.0, .5))
        r = first - S.matrix(c["chest"])[:, :3, 3]
        turn = (1.0 - stands * np.ones(n))[:, None] * np.cross(r, lack) / np.maximum((r * r).sum(-1, keepdims=True), .02)
        above = c.get("hips", c["chest"])
        A = S.matrix(above)[:, :3, :3] @ self.rig.bones[above]["rest"][:3, :3].T
        self._turn(out, c["chest"], _rolled(np.einsum("nji,nj->ni", A, turn)))

    def goes_with(self, name: str) -> tuple:
        """The bone that a part's name means, and where that part is as the figure stands at rest."""
        c, B = self.card, self.rig.bones
        side, _, what = name.rpartition(" ")
        if name in c.places:
            bone, *p = c.places[name]
        elif name in c.limbs:
            bone, p = c.limbs[name].bones[-1], self.chains[name].end
        elif name in B:
            bone, p = name, B[name]["rest"][:3, 3]
        else:
            if (joint := self._joint_of(side, what)) is not None:
                return joint
            if name in self.own_places and "hips" in c.body:  # where a hand hangs, and the like
                return c.body["hips"], np.asarray(self.own_places[name](self._at_rest)[0], float)
            bone = c.body.get(what if side in ("left", "right") else name)
            bone = bone[-1][0] if isinstance(bone, list) else bone and c.side(bone, side or "left")
            if bone is None:
                from palladion.rig.skeleton import _near

                raise KeyError(f"{name!r} is no part of this figure: {_near(name, (*c.places, *c.limbs, *(k for k in c.body), *B))}")
            p = B[c.side(c.body["arm"], side) if what == "shoulder" and "arm" in c.body else bone]["rest"][:3, 3]  # a shoulder is where the arm begins
        return bone, np.asarray(p, float)

    def _joint_of(self, side: str, what: str) -> tuple | None:
        """A wrist or an ankle, an elbow or a knee, where the card names the limbs' bones: the bone that goes from there or to there, and where it is at rest: one's hand goes round the limb a
        little before the hand of that, or right on the joint."""
        body, B = self.card.body, self.rig.bones
        for lower, end, last, first in (("forearm", "hand", "wrist", "elbow"), ("shin", "foot", "ankle", "knee")):
            if what in (last, first) and side in ("left", "right") and lower in body and end in body and what not in body:
                bone, tip = (self.card.side(body[k], side) for k in (lower, end))
                a, b = (B[x]["rest"][:3, 3] for x in (bone, tip))
                return bone, np.asarray(b + ABOVE_A_WRIST * (a - b) if what == last else a, float)
        if what == "wrist" and side in ("left", "right") and {"arm", "hand"} <= set(body) and what not in body:  # its card names no forearm: half the way to the shoulder is one
            top, tip = (B[self.card.side(body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            at = np.asarray(tip + .5 * ABOVE_A_WRIST * (top - tip), float)
            return self._drawn_by(tuple(at.tolist())) or self.card.side(body["hand"], side), at
        return None

    @functools.lru_cache(None)
    def _drawn_by(self, at: tuple) -> str | None:
        """The bone that most of the skin goes with, at rest, about a place."""
        much = {}
        for name, m in self.file.skins.meshes.items():
            if name in self.card.hidden:
                continue
            points = m.points if m.own is None else m.points @ m.own[0][:3, :3].T + m.own[0][:3, 3]
            near = numpy.maximum(1.0 - numpy.linalg.norm(points - at, axis=1) / (.2 * self._arm_long), 0.0)
            by = numpy.bincount(m.weight_group, m.weight * near[m.weight_point], len(m.meta["groups"]))
            for g, w in zip(m.meta["groups"], by):
                if g in self.rig.bones:
                    much[g] = much.get(g, 0.0) + float(w)
        best = max(much, key=much.get, default=None)
        return best if best is not None and much[best] > 0 else None

    @functools.cached_property
    def _arm_long(self) -> float:
        top, tip = (self.rig.bones[self.card.side(self.card.body[k], "left")]["rest"][:3, 3] for k in ("arm", "hand"))
        return float(numpy.linalg.norm(tip - top))

    def limb_round(self, name: str) -> tuple | None:
        """Of a part that a hand goes round, a wrist, a forearm, a knee: the bone, which way that goes at rest, out to its end, and all the bones that go with it; None of any other."""
        if name in self._controls.limbs or name in self.card.places or name in self.card.limbs:
            return None
        (bone, at), B, side = self.goes_with(name), self.rig.bones, name.split(" ")[0]
        if name.endswith(" wrist") and "forearm" not in self.card.body:
            top, tip = (B[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            return bone, np.asarray(tip - top, float) / np.linalg.norm(tip - top), None
        if bone not in self._in_limbs or name.endswith(" shoulder"):
            return None
        if (end := next((e for a, b in (("arm", "forearm"), ("forearm", "hand"), ("leg", "shin"), ("shin", "foot")) if a in self.card.body and b in self.card.body for s in SIDES if self.card.side(self.card.body[a], s) == bone for e in [self.card.side(self.card.body[b], s)]), None)) is None:
            return None
        way, whole = B[end]["rest"][:3, 3] - B[bone]["rest"][:3, 3], {bone}
        while more := {n for n, b in B.items() if b["parent"] in whole} - whole:
            whole |= more
        return bone, np.asarray(way, float) / np.linalg.norm(way), whole

    @functools.cached_property
    def _in_limbs(self) -> set:
        """The bones of its arms, legs and further limbs: where these are is known only once the limbs are put where they go."""
        c, B = self.card, self.rig.bones
        out = {b for chain in self.chains.values() for b in chain.limb.bones} | {c.side(c.body[k], s) for k in ("arm", "leg") if k in c.body for s in ("left", "right")}
        while more := {n for n, b in B.items() if b["parent"] in out} - out:
            out |= more
        return out

    def own_part(self, name: str) -> bool:
        """Whether a part of it is one to which a limb can go without going after itself: of the body before that, or another hand."""
        return name in self._controls.hands or self.by_its_hand(name) is not None or bool(bone := self.goes_with(name)[0]) and bone not in self._in_limbs

    def by_its_hand(self, name: str) -> tuple | None:
        """Of a wrist of its own, the hand that it goes with, and how far it is from there at rest: where a hand has come to is known as the other one goes for it."""
        side, _, what = name.rpartition(" ")
        if what != "wrist" or f"{side} hand" not in self._controls.hands:
            return None
        return f"{side} hand", self.goes_with(name)[1] - self.goes_with(f"{side} hand")[1]

    @staticmethod
    def _in_other(g, values, n, ended) -> tuple | None:
        """Of something that a limb has hold of and one of the figure's other hands may have in it, `("place", (goal, that hand, i))` as it lies in that one: how much it does, 0 or 1, its place, and
        which way two of its own ways go. `ended`: where hands have come to."""
        for h, (at, R) in ended.items():
            if ("place", (g, h, "has")) in values:
                full = lambda i: np.broadcast_to(np.asarray(values["place", (g, h, i)], float), (n,))  # noqa: B023, E731
                p, *ways = (np.einsum("nij,nj->ni", R, np.stack([full(k + i) for i in range(3)], 1)) for k in (0, 3, 6))
                return full("has")[:, None], at + p, ways
        return None

    @staticmethod
    def _goes_round(limb, goals, total, values, n, ended={}):
        """How a limb that has hold of what it is on is turned with that since it took hold of it: a hand on a steering wheel, on the handle of a door. Which way two of the thing's own ways
        go is told as three more numbers each of its place, and as they went then by the pose, `("was", goal, i)`; None where it has hold of nothing."""
        out = 0.0
        for g, v in goals:
            if (limb, ("along", g)) not in values or ("place", (g, 3)) not in values:
                continue
            full = lambda c: np.broadcast_to(np.asarray(values.get(c, 0.0), float), (n,))  # noqa: E731
            ways, was = ([np.stack([full(c(k + i)) for i in range(3)], 1) for k in (0, 3)] for c in (lambda i: ("place", (g, 3 + i)), lambda i: (limb, ("was", g, i))))  # noqa: B023
            if (its := Figure._in_other(g, values, n, ended)) is not None:
                ways = [a + its[0] * (b - a) for a, b in zip(ways, its[2])]
            now_, was = (_frame(x + 1e-9 * np.array([1.0, 0, 0]), z + 1e-9 * np.array([0, 0, 1.0])) for x, z in (ways, was))
            much = np.clip(full((limb, ("along", g))), 0.0, 1.0) * np.asarray(v, float) / np.maximum(total, 1e-9)
            out = out + much[:, None, None] * (now_ @ np.swapaxes(was, 1, 2) - np.eye(3))
        if np.ndim(out) == 0:
            return None
        R = np.eye(3) + out
        return _frame(R[:, :, 0], R[:, :, 2])

    @staticmethod
    def _hanging(x):
        """Where a hand hangs by itself, from the shoulder and in lengths of the arm: `x` 1 for the left one."""
        by = np.array([.17 * x, -.10, -.97])
        return by / np.linalg.norm(by) * 1.10

    @functools.cached_property
    def _hips_wide(self) -> float:
        """How far a leg begins from the middle, at most."""
        return max((abs(float(self.rig.bones[self.card.side(self.card.body["leg"], s)]["rest"][0, 3])) for s in SIDES), default=0.0) if "leg" in self.card.body else 0.0

    def _limbs(self, out, values, n, sits=None, steps={}, hung=None):
        """`_limbs_so`, twice where each of two hands goes for the other one at some time: neither can be the first to know where the other is then, and after the first time both are known."""
        goes_for = {limb for limb, w in values if isinstance(w, tuple) and w[0] == "on" and any(("place", (w[1], h, "itself")) in values for h in self._controls.hands)}
        if len(goes_for) < 2:
            return self._limbs_so(out, values, n, sits, steps, hung)
        before = dict(out)
        known = self._limbs_so(out, values, n, sits, steps, hung)
        out.clear(), out.update(before)
        return self._limbs_so(out, values, n, sits, steps, hung, known)

    def _limbs_so(self, out, values, n, sits=None, steps={}, hung=None, known={}):
        """Puts hands and feet where poses have them. `sits`: how much of it does; then feet that nothing is said of stand before it. `steps`: what a walk
        says: of feet, over where they stand, and of hands, as far as they hang. Returns where each hand has come to, and how it is turned."""
        S, ended = self._so_far(out, n), dict(known)  # where each hand has come to, and how it is turned
        waits = {limb for limb, w in values if isinstance(w, tuple) and w[0] in ("along", "on") and any(("place", (w[1], h, "has")) in values for h in self._controls.hands)}
        for limb in sorted(self._controls.limbs, key=lambda limb: limb in waits):  # one that has hold of what another has after that
            if limb in self.chains:  # one of its own (`_others`)
                continue
            side, kind = limb.split(" ")
            bone, top = self.card.side(self.card.body[kind], side), self.card.side(self.card.body["arm" if kind == "hand" else "leg"], side)
            goals = [(w[1], v) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "on"]
            walks = {k: v for (part, k), v in steps.items() if part == limb}
            if hung is not None and limb in self.swinging:
                hung[f"{limb}, 0"] = np.concatenate([S.matrix(top)[:, :3, 3], T.unit(self._hangs_by(S, 1 if side == "left" else -1))], 1)
            if not goals and (kind == "hand" or sits is None and not walks):
                continue
            total = sum((np.asarray(v, float) for _, v in goals), 0.0 * np.ones(n))
            if kind == "foot":  # as far as nothing is said of it, it stays where it stands
                stands = self.rig.bones[bone]["rest"][:3, 3]
                if walks and goals:  # while it walks it is the walk that has its feet
                    free = 1.0 - steps.get(("held", ""), 0.0)
                    goals, total = [(g, np.asarray(v, float) * free) for g, v in goals], total * free
                goals = [*goals, (Goal(tuple(float(x) for x in self._to_scene(stands))), np.maximum(1.0 - total, 0.0))]
                total = np.maximum(total, 1.0)
            shoulder = S.matrix(top)[:, :3, 3]
            to, far, half, held, along_with, places = 0.0, 0.0, 0.0, 0.0, 0.0, []
            lap = None  # the same of a hand that lies on its thigh, since that is where one that hangs is as it sits: and which way that goes and looks
            swings = None  # how much of it swings by its side, and which way the lower arm goes
            toes = 0.0  # how far a foot hangs
            about = None  # a turn of the hand, with what it holds, about what it is on
            if any((limb, k) in values for k in ("turn", "nod", "tilt")):
                about = turned(*(np.broadcast_to(np.asarray(values.get((limb, k), 0.0), float), (n,)) for k in ("turn", "nod", "tilt")))
            round_ = self._goes_round(limb, goals, total, values, n, ended)
            if kind == "hand":
                by_with = [(w[1], np.asarray(v, float)) for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "with" and np.any(v)]
            for g, v in goals:
                share = (np.asarray(v, float) / np.maximum(total, 1e-9) * np.ones(n))[:, None]
                by = np.stack([np.broadcast_to(np.asarray(values.get((limb, ("by", g, i)), 0.0), float), (n,)) for i in range(3)], 1)
                if about is not None and not isinstance(g.at, str):
                    by = np.einsum("nij,nj->ni", about, by)
                if round_ is not None and (limb, ("along", g)) in values:
                    by = np.einsum("nij,nj->ni", round_, by)
                if (limb, ("half", g, 0)) in values:
                    half = half + share * np.stack([np.broadcast_to(np.asarray(values[limb, ("half", g, i)], float), (n,)) for i in range(3)], 1)
                if (limb, ("held", g, 0)) in values:  # not the hand, what is in it goes there
                    held = held + share * np.stack([np.broadcast_to(np.asarray(values[limb, ("held", g, i)], float), (n,)) for i in range(3)], 1)
                    along_with = along_with + share * np.broadcast_to(np.asarray(values[limb, ("held", g, 3)], float), (n,))[:, None]
                p = self.where(g, S, values)
                if limb in waits and (its := self._in_other(g, values, n, ended)) is not None:
                    p = p + its[0] * (its[1] - p)
                p = p + by
                if (limb, ("sinks",)) in values and limb in self.swinging:  # under what it takes over
                    p = p + np.array([0.0, 0.0, self.swinging[limb][1]]) * (np.asarray(values[limb, ("sinks",)], float) * np.ones(n))[:, None]
                if walks and kind == "foot" and (g is goals[-1][0] or self._stands_on(g)):
                    p = p + np.stack([walks.get(k, 0.0) + 0.0 * by[:, 0] for k in "xyz"], 1)
                if kind == "hand" and g.at == f"{side} side":
                    p = p + self._hangs_easy(side, p - shoulder, S, values, n, 1.0 - .9 * steps.get(("held", ""), 0.0))
                if walks and kind == "hand" and g.at == f"{side} side":
                    way, lower, much = walking.swung(self, side, *(walks.get(k, 0.0) + 0.0 * by[:, 0] for k in ("arm", "elbow")), n)
                    p, swings = p + way, (share * much, lower)
                if kind == "hand" and g.at == f"{side} side":
                    if leant := leaning.keeps_off(self, values, S, n):  # beside a body that leans, and beside what that leans on, and in neither
                        p = p + leaning.beside(self, values, S, p, HAND_THICK * self._leg, n)
                        for off in leant:
                            p = p + off(p, HAND_THICK * self._leg)
                if kind == "hand" and g.at == f"{side} side" and self._thigh(side):
                    on, fore, down, lies = self._knee(side, S, sits, steps)
                    if sits is not None:
                        on_, fore_, down_ = self._lap(side, S, sits)
                        much = np.clip((sits - .15) / .85, 0.0, 1.0)[:, None]
                        much = much * much * (3 - 2 * much)
                        lies = much + (1 - much) * lies
                        on, fore, down = (a + much / np.maximum(lies, 1e-6) * (b - a) for a, b in ((on, on_), (fore, fore_), (down, down_)))
                    p, lap = p + lies * (on - p), (share * lies, fore, down)
                if kind == "foot" and g is not goals[-1][0] and not isinstance(g.at, str):  # its sole is there, and on top of a thing
                    p = p + np.array([0.0, 0.0, float(stands[2]) - self.card.ground]) + np.stack([0.0 * by[:, 0], 0.0 * by[:, 0], np.broadcast_to(np.asarray(values.get((limb, ("half", g, 2)), 0.0), float), (n,))], 1)
                if kind == "foot" and sits is not None and (g is goals[-1][0] or self._stands_on(g)):  # under the knees
                    p = p + self._before(limb, S, stands, sits)
                    if self._thigh(side) and "hips" in self.card.body:
                        p, falls = riding.hangs(self, side, S, p, sits, np.stack([np.broadcast_to(np.asarray(values.get(("rides", ("legs", i)), 0.0), float), (n,)) for i in range(3)], 1) * (1.0, 1.0, .5))
                        toes = toes + share[:, 0] * falls
                    if ("hips", ("drawn",)) in values and side == SIDES[self.seed % 2]:
                        p = p + self._leg * self._drawn_back(S, np.asarray(values["hips", ("drawn",)], float) * (1.0 - walks.get("own", 0.0)) * np.ones(n), 1.0 - steps.get(("held", ""), 0.0))
                places.append((share[:, 0], p - shoulder, np.linalg.norm(p - shoulder, axis=1)))
            for (share, d, away), v in zip(places, _evenly_round(places)):
                to, far = to + v[:, None] * d, far + share * away
            if kind == "hand" and len(places) > 1 and any(g.at == f"{side} side" for g, _ in goals):
                to, far = self._folds(side, goals, places, to, far, S)
            if ("gaze", ("hand sway", side, 0)) in values and kind == "hand":  # what is held up in the air is never quite still; what lies on something is
                free = sum((share for (g, _), (share, _, _) in zip(goals, places) if g.point and not any((limb, (k, g, 0)) in values for k in ("half", "held"))), 0.0 * np.ones(n))
                free = free * (1.0 - np.clip(sum((v for k, v in by_with if k != "wrist"), 0.0), 0.0, 1.0))  # nor are fingers on what they are told to touch
                sway = np.stack([np.broadcast_to(np.asarray(values["gaze", ("hand sway", side, k)], float), (n,)) for k in range(3)], 1)
                long = float(np.linalg.norm(self.rig.bones[bone]["rest"][:3, 3] - self.rig.bones[top]["rest"][:3, 3]))
                to = to + long * (free * np.clip(1.6 + 2.5 * to[:, 2] / long, 0.0, 1.0))[:, None] * sway
            to = to + shoulder
            if kind == "hand" and self._room is not None:  # its own head is in nobody's way: a hand that isn't put on the face goes round it
                free = sum((share for (g, _), (share, _, _) in zip(goals, places) if not isinstance(g.at, str)), 0.0 * np.ones(n))
                there = sum((share for (g, _), (share, _, _) in zip(goals, places) if (limb, ("held", g, 0)) in values), 0.0 * np.ones(n)) * np.clip(total, 0.0, 1.0)
                free = free * (1.0 - _eased(there, .5, .5))  # but a hat's brim, a telephone, a comb it takes where that is
                last, middle, size = self._room
                H = S.matrix(last)[:, :3, :3] @ self.rig.bones[last]["rest"][:3, :3].T
                off = np.einsum("nji,nj->ni", H, to - self._goes(S, last, middle))
                deep = np.sqrt(((off / size) ** 2).sum(-1) + 1e-4)
                out_ = np.maximum(deep, .25)
                more = free * (np.sqrt(np.sqrt(np.sqrt(1.0 + out_ ** -8.0))) - 1.0) * np.clip((1.6 - deep) / .4, 0.0, 1.0)
                to = to + more[:, None] * np.einsum("nij,nj->ni", H, off)
                for (g, _), (share, _, _) in zip(goals, places):  # and what goes to an ear comes from that side, and not past chin and mouth
                    if isinstance(g.at, str) and g.at in self.own_places and self.card.places.get(g.at, ("",))[0] == last:
                        x, is_ = (1.0 if side == "left" else -1.0), np.einsum("nji,nj->ni", H, self.where(g, S, values) - self._goes(S, last, middle))
                        beside = _eased(x * is_[:, 0] / size[0], .4, .4)
                        lacks = x * is_[:, 0] + AT_ITS_SIDE * size[0] - x * np.einsum("nji,nj->ni", H, to - self._goes(S, last, middle))[:, 0]
                        to = to + (4 * share * (1.0 - share) * beside * _above(lacks, .1 * size[0]) * x)[:, None] * H[:, :, 0]
            if kind == "hand" and self._girth is not None:  # nor is a place of the scene in its body, which came there since: the hand comes before that
                on_it = lambda g: np.clip(sum((np.asarray(values.get(("place", (g, part, "has")), 0.0), float) for part in g.own), 0.0), 0.0, 1.0)  # noqa: E731  what it has on then
                free = sum((share * (1.0 - on_it(g)) for (g, _), (share, _, _) in zip(goals, places) if not isinstance(g.at, str)), 0.0 * np.ones(n))
                to = to + free[:, None] * self._before_its_trunk(to, side, S)
            trails = None
            if kind == "hand" and any((limb, ("rate", g)) in values for g, _ in goals):
                pace = 0.0  # metres a second
                for g, _ in goals:
                    if (limb, ("rate", g)) in values:
                        pace = pace + (np.asarray(values[limb, ("rate", g)], float) * np.ones(n))[:, None] * (self.where(g, S, values) + np.stack([np.broadcast_to(np.asarray(values.get((limb, ("by", g, i)), 0.0), float), (n,)) for i in range(3)], 1) - shoulder)
                long = float(np.linalg.norm(self.rig.bones[bone]["rest"][:3, 3] - self.rig.bones[top]["rest"][:3, 3]))
                up = LIFTS * ((pace * pace).sum(-1)[:, None] * np.array([0.0, 0.0, 1.0]) - pace[:, 2:] * pace)  # the faster, the more its way is a bow
                to = to + up / np.sqrt(1 + (up * up).sum(-1) / (.15 * long) ** 2)[:, None]
                trails = -TRAILS / long * pace
            d = to - shoulder
            to = shoulder + d * (far / np.maximum(np.linalg.norm(d, axis=1), 1e-9))[:, None]  # round the shoulder and not through it
            get = lambda k: np.stack([np.broadcast_to(np.asarray(values.get((limb, (k, i)), 0.0), float), (n,)) for i in range(3)], 1) * (1, -1, 1)  # noqa: E731, B023
            f, p = get("fingers"), get("palm")
            R = np.repeat(np.eye(3)[None], n, 0) if about is None else about
            if walks and kind == "foot":
                R = turned(walks.get("turn", 0.0) + 0.0 * total, walks.get("nod", 0.0) + 0.0 * total, 0.0 * total) @ R
                if "toes" in self.card.body and "toes" in walks:  # they stay flat as the heel comes up
                    self._turn(out, self.card.side(self.card.body["toes"], side), turned(0.0 * total, walks["toes"], 0.0 * total))
            if np.ndim(toes):
                R = turned(0.0 * total, -riding.TOES * toes, 0.0 * total) @ R
            hand = self.hand(side) if kind == "hand" else None
            if hand is not None:
                body = S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
                x = 1 if side == "left" else -1
                # Not told, the fingers go on as the arm does, and the palm looks to the body.
                along = T.unit(to - shoulder)
                if swings is not None:
                    along = along + swings[0] * (swings[1] - along)
                along = T.unit(along + .35 * (body @ np.array([-.3 * x, -1., 0])))
                if swings is not None and "hand" in walks:  # it trails behind the lower arm
                    along = _rolled(np.stack([-(swings[0][:, 0] * walks["hand"]), 0.0 * total, 0.0 * total], 1)) @ along[:, :, None]
                    along = along[:, :, 0]
                if lap is not None:
                    along = T.unit(along + lap[0] * (lap[1] - along))
                lies = self._lies_on(values, limb, goals, total, n)  # as it does on that place of the body, wherever that is turned
                along_ = along
                for g, much, (F0, _, _) in lies:
                    H = S.matrix(bone_ := self.card.places[g.at][0])[:, :3, :3] @ self.rig.bones[bone_]["back"][:3, :3]
                    along = along + much[:, None] * (H @ F0[:, 0] - along_)
                f = _else(f, along)
                usual = sum((np.asarray(v, float) * np.ones(n))[:, None] * (self._faces(g.at, S) if g.at in self.card.places else body @ np.array([-1. * x, .35, -.2])) for g, v in goals)
                if lap is not None:
                    usual = usual + lap[0] * (lap[2] - usual)
                # Where the palm looks is said and not where the fingers go, they lie as flat as the palm does.
                flat = np.clip(np.linalg.norm(p, axis=1), 0.0, 1.0) * (1 - np.clip(np.linalg.norm(get("fingers"), axis=1), 0.0, 1.0))
                usual = usual_ = T.unit(usual)
                for g, much, (F0, _, _) in lies:
                    H = S.matrix(bone_ := self.card.places[g.at][0])[:, :3, :3] @ self.rig.bones[bone_]["back"][:3, :3]
                    usual = usual + much[:, None] * (H @ F0[:, 2] - usual_)
                p = _else(p, T.unit(usual))
                f = f - p * (flat * (f * p).sum(-1))[:, None] * .999
                F = _frame(f, p)
                if about is not None:
                    F = about @ F
                if round_ is not None:
                    F = round_ @ F
                if (limb, ("leans", 0)) in values:  # by itself, to have a thing better
                    F = F @ _rolled(np.stack([np.broadcast_to(np.asarray(values.get((limb, ("leans", i)), 0.0), float), (n,)) for i in range(3)], 1))
                if trails is not None:  # the wrist goes first, and the hand after it
                    by = np.cross(F[:, :, 0], trails)
                    F = _rolled((1.0 - along_with if np.ndim(held) else 1.0) * by / np.sqrt(1 + (by * by).sum(-1) / .55 ** 2)[:, None]) @ F
                # What is put there is the palm, or the part of the hand that is named.
                shape = self._held(values, limb, n) or {k: np.atleast_2d(np.asarray(v, float)) for k, v in HANDS["relaxed"].items()}
                part = sum((v * np.ones(n))[:, None] * hand.grip(k, shape) for k, v in by_with) if by_with else np.zeros(3)
                rest = 1 - sum(v for _, v in by_with) if by_with else 1.0
                by_tips = sum((share for (g, _), (share, _, _) in zip(goals, places) if g.at in BY_FINGERS), 0.0 * np.ones(n))[:, None]
                part = np.broadcast_to(part, (n, 3)) + (rest * np.ones(n))[:, None] * (hand.grip("palm", shape) * (1 - by_tips) + hand.grip("fingers", shape) * by_tips)
                part_ = part
                for _, much, (_, at, _) in lies:
                    part = part + much[:, None] * (at - part_)
                if np.ndim(held):
                    part = part * (1.0 - along_with) + held @ hand.frame

                def wrist_at(F, on=to):
                    """Where the wrist is for that to be there, the hand held so."""
                    at = on - np.einsum("nij,nj->ni", F, part)
                    if np.ndim(half):  # onto the side of a thing that the palm looks at, not into its middle
                        palm = F[:, :, 2]
                        flat = rest + sum(v for k, v in by_with if k in ("palm", "fingers")) if by_with else rest
                        A = numpy.linalg.inv(self._to_own[0])
                        size = float(numpy.linalg.norm(A[:, 0]))
                        if any(k == "pinch" for k, _ in by_with):  # and what is pinched is between the pads, from that end of it that the palm looks at, no deeper than they are long
                            much = sum(v for k, v in by_with if k == "pinch") * np.ones(n)
                            to_end = (palm @ (A / size).T) * half
                            deep = np.sqrt((to_end * to_end).sum(-1) + 1e-12)
                            over = np.maximum(deep - 2.2 * size * hand.flesh["index"][1], 0.0) if "index" in hand.flesh else deep
                            at = at - (much * over / (deep * deep) / size)[:, None] * ((to_end * half) @ (A / size))
                        at = at - (flat / size * np.sqrt((((palm @ (A / size).T) * half) ** 2).sum(-1) + 1e-12))[:, None] * palm
                    return at

                elbow = np.stack([np.broadcast_to(np.asarray(values.get((f"{side} elbow", k), 0.0), float), (n,)) for k in "xyz"], 1) * (1, -1, 1)
                F, elbow = self._at_ease(shoulder, wrist_at, F, np.einsum("nij,nj->ni", body, elbow), *(T.unit(body @ (v * (x, 1.0, 1.0))) for v in ELBOW), side, S, (1.0 - np.clip(along_with, 0.0, 1.0))[:, 0] if np.ndim(held) else 1.0)
                R, to = F @ hand.frame.T, wrist_at(F)
            elif np.ndim(held):
                to = to - np.einsum("nij,nj->ni", R, held)
            self.wants[limb] = to
            if kind == "hand":
                to = shoulder + self._no_longer(to - shoulder, side)
            ended[limb] = to, R
            if f"{limb}|elbow" not in out and kind == "hand" and "elbow" in self.card.body:
                if hand is None:
                    x, body = 1 if side == "left" else -1, S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
                    e = np.stack([np.broadcast_to(np.asarray(values.get((f"{side} elbow", k), 0.0), float), (n,)) for k in "xyz"], 1) * (1, -1, 1)
                    elbow = _else(np.einsum("nij,nj->ni", body, e), _goes_out(*(T.unit(body @ (v * (x, 1.0, 1.0))) for v in ELBOW), T.unit(to - shoulder)))
                    elbow = self._out_of_its_trunk(elbow, shoulder, to - shoulder, side, S)
                self._put(out, self.card.side(self.card.body["elbow"], side), (shoulder + to) / 2 + T.unit(elbow) * .6, None, n)
            low = self.card.body.get("forearm" if kind == "hand" else "shin")
            if low is None:
                M = self.rig.bones[bone]["rest"]
                self._put(out, bone, to, R @ M[:3, :3], n)
                continue
            joint = "elbow" if kind == "hand" else "knee"
            way = np.stack([np.broadcast_to(np.asarray(values.get((f"{side} {joint}", k), 0.0), float), (n,)) for k in "xyz"], 1) * (1, -1, 1)
            x = 1 if side == "left" else -1
            usual = ELBOW[0] * (x, 1.0, 1.0) if kind == "hand" else np.array([.10 * x, -1., 0])
            about = S.matrix(p_ := self.card.body["chest" if kind == "hand" else "hips"])[:, :3, :3] @ self.rig.bones[p_]["rest"][:3, :3].T
            usual = T.unit(about @ usual)
            if kind == "hand":
                usual = _goes_out(usual, T.unit(about @ (ELBOW[1] * (x, 1.0, 1.0))), T.unit(to - shoulder))
            if kind == "foot":  # a knee goes over its foot as much as with the hips
                usual = T.unit(usual + T.unit(R @ np.array([.10 * x, -1., 0])))
            way = elbow if hand is not None else self._out_of_its_trunk(_else(np.einsum("nij,nj->ni", about, way), usual), shoulder, to - shoulder, side, S) if kind == "hand" else _else(np.einsum("nij,nj->ni", about, way), usual)
            self._bends(out, S, [top, self.card.side(low, side), bone], to, R, way, np.array([0, 1. if kind == "hand" else -1., 0]), n)
        return ended

    def _lies_on(self, values, limb, goals, total, n) -> list:
        """The places of its own body that a hand lies on by itself (`laid.py`), as a pose says nothing of how it is turned and what of it is there: each goal, how much of the hand is so there, and how it lies."""
        out, given = [], [np.asarray(values.get((limb, k), 0.0), float) for k in (("fitted",), ("with", "wrist"), ("with", "palm"), ("with", "fingers"), ("with", "pinch"))]
        if self.hand(limb.split(" ")[0]) is None or not any(isinstance(g.at, str) and g.at in self.card.places for g, _ in goals):
            return out
        free = 1.0 - np.clip(sum(given) * np.ones(n), 0.0, 1.0)
        for w in ("fingers", "palm"):
            free = free * (1.0 - np.clip(sum((np.asarray(values.get((limb, (w, i)), 0.0), float) ** 2 for i in range(3)), 0.0 * np.ones(n)), 0.0, 1.0))
        drawn = {w[1]: v for (name, w), v in values.items() if name == limb and isinstance(w, tuple) and w[0] == "drawing"} or {"relaxed": 1.0}
        for g, v in goals:
            for d, much in drawn.items() if isinstance(g.at, str) and g.at in self.card.places else ():
                if (its := laid.lies(self, limb.split(" ")[0], g.at, d)) is not None:
                    much = np.clip(np.asarray(much, float), 0.0, 1.0) * free * np.asarray(v, float) / np.maximum(total, 1e-9)
                    if not isinstance(much, numpy.ndarray) or much.any():
                        out.append((g, much, its))
        return out

    def _folds(self, side, goals, places, to, far, S):
        """The way of a hand between where it is held up and where it hangs: not out from the body as on a hinge. The upper arm goes down first, or comes up last, with the elbow bent,
        and the hand goes by the front."""
        hangs = sum((share for (g, _), (share, _, _) in zip(goals, places) if g.at == f"{side} side"), 0.0 * far)
        long = self.swinging[f"{side} hand"][1] if f"{side} hand" in self.swinging else None
        if long is None:
            return to, far
        up = sum((share * d[:, 2] for (g, _), (share, d, _) in zip(goals, places) if g.at != f"{side} side"), 0.0 * far) / np.maximum(1.0 - hangs, 1e-3) / long
        much = 4 * np.clip(hangs, 0.0, 1.0) * (1 - np.clip(hangs, 0.0, 1.0)) * np.clip((up - FOLDS_FROM[0]) / (FOLDS_FROM[1] - FOLDS_FROM[0]), 0.0, 1.0)
        there = [sum((share[:, None] * d for (g, _), (share, d, _) in zip(goals, places) if (g.at == f"{side} side") == which), 0.0 * to) / np.maximum(hangs if which else 1.0 - hangs, 1e-3)[:, None] for which in (True, False)]
        much = much * np.clip(np.sqrt(((there[1] - there[0]) ** 2).sum(-1) + 1e-12) / long / FOLDS_OVER, 0.0, 1.0)
        body = S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
        out = np.einsum("nji,nj->ni", body, to)[:, 0] * (1 if side == "left" else -1)  # how far out to its own side
        aside, ahead = (np.einsum("nij,j->ni", body, np.array(v)) for v in ((1.0 if side == "left" else -1.0, 0.0, 0.0), (0.0, -1.0, 0.0)))
        to = to - (FOLDS[1] * much * np.maximum(out - .10 * long, 0.0))[:, None] * aside + (FOLDS[2] * long * much)[:, None] * ahead
        return to, far * (1.0 - FOLDS[0] * much)

    def _hangs_easy(self, side, d, S, values, n, loose=1.0):
        """What a hand that hangs `d` from its shoulder does over that: it is held in a little, more or less from one time to the next, and comes after a body that turns, on a
        spring of its own (`stage.Figure._swung`), as far as it is `loose`: who walks swings it."""
        by = 0.0 * d
        if ("gaze", ("stands", side, "easy")) in values:
            easy = (loose * np.broadcast_to(np.asarray(values["gaze", ("stands", side, "easy")], float), (n,)))[:, None]
            long, x = float(np.linalg.norm(self._hanging(1.0))), 1.0 if side == "left" else -1.0
            arm = np.linalg.norm(d, axis=1, keepdims=True) / long
            B = S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
            by = easy * (-HELD_IN[0] * d + arm * (B @ np.array([HELD_IN[2] * x, -HELD_IN[1], 0.0])))
            if ("gaze", ("hand sway", side, 0)) in values:  # and it is never quite still
                aside, ahead, up, bent = (loose * np.broadcast_to(np.asarray(values.get(("gaze", ("hand sway", side, k)), 0.0), float), (n,)) for k in range(4))
                by = by + arm * long * np.einsum("nij,nj->ni", B, np.stack([.6 * aside, -.6 * ahead, 0.0 * up], 1)) - np.maximum(bent + up, 0.0)[:, None] * d
        if ("gaze", ("startled", "hands")) in values:
            much = (loose * np.broadcast_to(np.asarray(values["gaze", ("startled", "hands")], float), (n,)))[:, None]
            x, B = 1.0 if side == "left" else -1.0, S.matrix(self.card.body["chest"])[:, :3, :3] @ self.rig.bones[self.card.body["chest"]]["rest"][:3, :3].T
            by = by + much * (-START["hangs"][0] * d + np.linalg.norm(d, axis=1, keepdims=True) * (B @ np.array([START["hangs"][2] * x, -START["hangs"][1], 0.0])))
        thrown = self._thrown(f"{side} hand", d + by, values, n, loose)
        return by if thrown is None else by + np.einsum("nij,nj->ni", thrown, d + by) - d - by

    def _thrown(self, name, way, values, n, loose=1.0):
        """How far a limb that nothing is said of is turned behind the body that has it, as `("hangs", (its name, 0, axis))` says; None if nothing does. `way`: how it goes."""
        if ("hangs", (name, 0, 0)) not in values:
            return None
        aside = np.stack([np.broadcast_to(np.asarray(values["hangs", (name, 0, k)], float), (n,)) for k in range(3)], 1)
        return _rolled(np.cross(T.unit(way), aside) * (loose * np.ones(n))[:, None])

    @functools.cached_property
    def swinging(self) -> dict:
        """What of it comes after the body on a spring, by its name: of how many bones, how long it is, and on which spring: what its card has hanging from it, arms, and limbs of its
        own that it doesn't stand on."""
        out, B = {}, self.rig.bones
        for name, of in self.card.hangs.items():
            joints = [B[b]["rest"] for b in of["bones"]]
            last = numpy.asarray(of["to"], float) - joints[-1][:3, 3] if "to" in of else B[of["bones"][-1]]["length"]
            out[name] = len(joints), float(sum(numpy.linalg.norm(b[:3, 3] - a[:3, 3]) for a, b in zip(joints, joints[1:])) + numpy.linalg.norm(last)), self.card.swings[name]
        if {"arm", "chest"} <= set(self.card.body):
            for hand in self._controls.hands:
                a, b = (numpy.asarray(B[self.card.side(self.card.body[k], hand.split(" ")[0])]["rest"], float)[:3, 3] for k in ("arm", "hand"))
                out[hand] = 1, float(numpy.linalg.norm(b - a)), ARM_SWINGS
        for name, chain in self.chains.items():
            if not chain.limb.stands and name not in out:
                out[name] = 1, float(chain.long), LIMB_SWINGS
        return out

    def _at_ease(self, shoulder, wrist_at, F, told, usual, other, side, S, gives=1.0):
        """How a hand is held, and where its elbow goes out to, so that the wrist bends as a wrist does. The elbow goes round to where the lower arm comes
        in as the fingers go on, as far as a pose doesn't say where it is; and of what is still more than some 65 degrees a third is left, as far as the hand `gives`: one that has something in it would tip that."""
        L1, L2 = self._arm_long(side)

        def lower(way):
            """Which way the lower arm goes, and the whole."""
            d = self._no_longer(wrist_at(F) - shoulder, side)
            far = np.clip(np.sqrt((d * d).sum(-1) + 1e-12), abs(L1 - L2) * 1.0001 + 1e-6, (L1 + L2) * (1 - 1e-7))
            d = T.unit(d)
            up = np.cross(d, T.unit(np.cross(way, d)))
            lean = np.arccos(np.clip((L1 ** 2 + far ** 2 - L2 ** 2) / (2 * L1 * far), -1, 1))[:, None]
            return T.unit(d * far[:, None] - (d * np.cos(lean) + up * np.sin(lean)) * L1), d

        usual = _goes_out(usual, other, T.unit(wrist_at(F) - shoulder))
        way = _else(told, usual)
        v, d = lower(way)
        f = F[:, :, 0]
        bend = _turn_to(v, f)
        much = np.clip((np.sqrt((bend * bend).sum(-1) + 1e-12) - .6) / .9, 0.0, 1.0)
        much = much * much * (3 - 2 * much)
        u = T.unit(usual - (usual * d).sum(-1)[:, None] * d)
        round_ = np.cross(d, u)
        by = -.9 * much * (round_ * f).sum(-1)  # so much further round where it hangs, and none if that would be the other side
        way = self._out_of_its_trunk(_else(told, u * np.cos(by)[:, None] + round_ * np.sin(by)[:, None]), shoulder, self._no_longer(wrist_at(F) - shoulder, side), side, S)
        bend = _turn_to(lower(way)[0], f)
        a = np.sqrt((bend * bend).sum(-1) + 1e-12)
        ramp = np.clip(a - .9, 0.0, .5)
        over = ramp * ramp + np.maximum(a - 1.4, 0.0)
        return _rolled(-(.65 * gives * over / a)[:, None] * bend) @ F, way

    def _no_longer(self, d, side):
        """The way from a shoulder to its wrist, for an arm that is no longer than it is, and never quite straight: from there on the least bend would throw the elbow out at once."""
        c, B = self.card, self.rig.bones
        long = float(numpy.linalg.norm(numpy.asarray(B[c.side(c.body["hand"], side)]["rest"], float)[:3, 3] - numpy.asarray(B[c.side(c.body["arm"], side)]["rest"], float)[:3, 3]))
        r, room = np.sqrt((d * d).sum(-1) + 1e-12), min(1.0 + STRETCH[1], sum(self._arm_long(side)) / long) - STRETCH[0]
        x = np.maximum(r / long - STRETCH[0], 0.0)
        return d * (np.minimum(r, STRETCH[0] * long) + long * room * (1.0 - np.exp(-x / room)))[:, None] / r[:, None]

    def _arm_long(self, side) -> tuple:
        """How long the upper and the lower arm are."""
        c, B = self.card, self.rig.bones
        at = [numpy.asarray(B[c.side(c.body[k], side)]["rest"], float)[:3, 3] for k in ("arm", "forearm", "hand") if k in c.body]
        return tuple(float(numpy.linalg.norm(b - a)) for a, b in zip(at, at[1:])) if len(at) == 3 else (.5 * float(numpy.linalg.norm(at[1] - at[0])),) * 2

    @functools.cached_property
    def _girth(self):
        """How wide and how deep it is between its shoulders and its hips, an arm's own thickness with it: `(its middle at rest: across, ahead and how high, from where to where from there, rows of the half width,
        the half depth and how far the middle is behind, each at that height and how much more a metre up)`; None for one that has no such trunk, or no arms."""
        if not self.trunk:
            return None
        c, B, P = self.card, self.rig.bones, self.points
        a, b = (numpy.asarray(B[c.side(c.body["arm"], side)]["rest"], float)[:3, 3] for side in ("left", "right"))
        low, high, middle, half = float(numpy.asarray(B[c.body["hips"]]["rest"], float)[2, 3]), float((a[2] + b[2]) / 2), (a + b) / 2, abs(float(a[0] - b[0])) / 2
        rows = []
        for z in low + numpy.linspace(.3, .9, 5) * (high - low):
            skin = P[(abs(P[:, 2] - z) < .08 * (high - low)) & (abs(P[:, 0] - middle[0]) < .9 * half) & (abs(P[:, 1] - middle[1]) < 1.5 * half)]
            if len(skin) >= 12:
                front, back = numpy.quantile(skin[:, 1], (.03, .97))
                rows.append((z, min(float(numpy.quantile(abs(skin[:, 0] - middle[0]), .94)), .9 * half), (back - front) / 2, (back + front) / 2 - middle[1]))
        if len(rows) < 3:
            return None
        rows = numpy.array(rows)
        at = float(rows[:, 0].mean())
        more, there = numpy.polyfit(rows[:, 0] - at, rows[:, 1:], 1)
        upper = float(numpy.linalg.norm(numpy.asarray(B[c.side(c.body["forearm"], "left")]["rest"], float)[:3, 3] - a)) if "forearm" in c.body else half
        there[:2] += .5 * arms.THICK * arms.FLESH * upper
        return numpy.array([middle[0], middle[1], at]), (float(rows[0, 0]) - at, high - at), there, more

    def _out_of_its_trunk(self, way, shoulder, to, side, S):
        """Which way an elbow goes out to, `way`, turned on round the line from its shoulder to the wrist as far as the arm would else be in its own trunk: a pose says that for its own moment, and between two of them
        what is right for either may not be."""
        if self._girth is None:
            return way
        middle, span, there, more = self._girth
        L1, L2 = self._arm_long(side)
        far = np.clip(np.sqrt((to * to).sum(-1) + 1e-12), abs(L1 - L2) * 1.0001 + 1e-6, (L1 + L2) * (1 - 1e-7))
        d = T.unit(to)
        u = T.unit(way - (way * d).sum(-1)[:, None] * d)
        on = (L1 ** 2 + far ** 2 - L2 ** 2) / (2 * far)
        off = np.sqrt(np.maximum(L1 ** 2 - on * on, 0.0) + 1e-9 * L1 ** 2)  # how far the elbow is from that line
        chest = self.card.body["chest"]
        M = S.matrix(chest) @ self.rig.bones[chest]["back"]  # all as the chest has it at rest
        size = np.sqrt((M[:, :3, 0] ** 2).sum(-1))[:, None]
        back = lambda v: np.einsum("nji,nj->ni", M[:, :3, :3], v) / (size * size)  # noqa: E731
        from_, d, u = back(shoulder - M[:, :3, 3]) - middle, back(d), back(u)
        v = np.cross(d, u) * size  # the third side
        by = 0.0 * on
        ahead = 1.5 * np.clip(2.0 * (from_ + far[:, None] * d)[:, 1] / there[1] - 1.0, -1.0, 1.0)  # it comes out before the chest wherever it is in there, and behind it only with a hand that is behind the back
        for _ in range(3):
            goes, turns = u * np.cos(by)[:, None] + v * np.sin(by)[:, None], v * np.cos(by)[:, None] - u * np.sin(by)[:, None]
            push, much = 0.0, (.12 * L1) ** 2
            for share, along in ((.6, .6 * on), (1.0, on), (.65, on + .35 * (far - on))):  # on the upper arm, at the elbow, and on the lower arm
                p = from_ + along[:, None] * d + (share * off)[:, None] * goes
                wide, deep, behind = (there[k] + more[k] * np.clip(p[:, 2], *span) for k in range(3))
                x, y = p[:, 0], p[:, 1] - behind
                q = np.sqrt((x / wide) ** 2 + (y / deep) ** 2 + 1e-6)
                nx, ny = x / (wide * wide * q), y / (deep * deep * q)
                steep = np.sqrt(nx * nx + ny * ny + 1e-9)
                into = np.maximum(1.0 - q, 0.0) / steep * np.clip((span[1] - p[:, 2]) / (.3 * L1) + .5, 0.0, 1.0)
                nx, ny = nx / steep, ny / steep + ahead
                lever = share * off * (nx * turns[:, 0] + ny * turns[:, 1]) / np.sqrt(nx * nx + ny * ny + 1e-6)
                counts = into / (into + .05 * L1)
                push, much = push + counts * into * lever, much + counts * lever * lever
            by = by + .6 * np.tanh(push / much / .6)
        return _spun_round(T.unit(to), way, by)

    def _before_its_trunk(self, to, side, S):
        """How far a wrist that is to be at `to` goes from there so that it isn't in its own trunk: out before the chest or aside, whichever is nearer, and behind it only from its very back."""
        middle, span, there, more = self._girth
        L1, _ = self._arm_long(side)
        chest = self.card.body["chest"]
        M = S.matrix(chest) @ self.rig.bones[chest]["back"]
        back = 1.0 / (M[:, :3, 0] ** 2).sum(-1)[:, None]
        p = np.einsum("nji,nj->ni", M[:, :3, :3], to - M[:, :3, 3]) * back - middle
        z, x, y = p[:, 2], p[:, 0], p[:, 1]
        wide, deep, behind = (there[k] + more[k] * np.clip(z, *span) for k in range(3))
        within = np.clip((span[1] - z) / (.3 * L1) + .5, 0.0, 1.0) * np.clip((z - span[0]) / (.3 * L1) + .5, 0.0, 1.0)
        u, v = x / wide, (y - behind) / deep
        q = np.sqrt(u * u + v * v + 1e-6)
        # Straight out from its middle and before it, but for a place at its very back; how far that is to its skin.
        wx, wy = u / q, v / q - np.clip(6.0 - 8.0 * v, -1.0, 1.0) * (2.2 - 1.2 * np.minimum(q, 1.0))
        size = np.sqrt(wx * wx + wy * wy + 1e-4)
        wx, wy = wx / size, wy / size
        on = u * wx + v * wy
        far = np.where(q < 1.0, np.sqrt(on * on + np.maximum(1.0 - q * q, 0.0)) - on, 0.0) * within
        by = np.stack([far * wx * wide, far * wy * deep, 0.0 * x], 1)
        return np.einsum("nij,nj->ni", M[:, :3, :3], by)

    def _by_turns(self, values) -> list:
        """The limbs that only this figure has, one that hangs from another after that, and one that goes to a place on another, as a hose does that is fast to an arm: `[(name, chain,
        the bones that it hangs from and that its places go with)]`."""
        B, rows, out = self.rig.bones, [], []
        for name, chain in self.chains.items():
            on = {self.card.places[w[1].at][0] for (at, w) in values if at == name and isinstance(w, tuple) and w[0] == "on" and isinstance(w[1].at, str) and w[1].at in self.card.places}
            rows.append((name, chain, up := limbs.above(chain.limb.bones[0], B), up | {b for bone in on if bone for b in (bone, *limbs.above(bone, B))}))
        waits = lambda k, by: any(rows[k][by] & set(c.limb.bones) for i, (_, c, *_) in enumerate(rows) if i != k)  # noqa: E731
        while rows:
            k = next((k for by in (3, 2) for k in range(len(rows)) if not waits(k, by)), 0)  # of two that go to each other, one that hangs from none of the rest
            name, chain, _, after = rows.pop(k)
            out.append((name, chain, after))
        return out

    def _feeds(self, values, steps, sits, n) -> dict:
        """How far one whose card says how it `eats` from the ground does so (`Course`): as its word says, and as its mouth is put somewhere low before its feet, so that its neck and its
        forelegs do what theirs is and only what is wanting is left to `_touches`. Of one that sits or lies the word is a place for its mouth, for it hasn't its feet under it."""
        if "eats" not in self.card.courses or "food" not in self.own_places:
            return {}
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n,))  # noqa: E731
        said = lambda name: values.get(("face", ("number", name)), 0.0) + steps.get(("word", name), 0.0)  # noqa: E731
        down = [np.clip(full(sits), 0.0, 1.0)] if sits is not None else []
        down += [np.clip(full(v), 0.0, 1.0) for name, course in self.card.courses.items() if course.settles and name != "eats" and np.ndim(v := said(name)) + (np.ndim(v) == 0 and v != 0)]
        stands, goals = full(1.0), [(w[1], w[2], v) for (name, w), v in values.items() if name == "head" and isinstance(w, tuple) and w[0] == "on"]
        if down:  # from the one to the other it doesn't stand between: its head comes up as it begins to go down, and goes to its food again once it is there
            gone, here = [np.clip(np.minimum(sum(down), 1.0) * a - b, 0.0, 1.0) for a, b in ((1 / FEEDS[0], 0.0), (1 / (1 - FEEDS[1]), FEEDS[1] / (1 - FEEDS[1])))]
            stands, there = 1.0 - gone * gone * (3 - 2 * gone), here * here * (3 - 2 * here)
        word = np.clip(full(said("eats")), 0.0, 1.0)
        much = word * stands
        with plainly():  # what it is at rest is kept, and worked out as it is asked for
            food, parts = self.own_places["food"](self._at_rest)[0], {part: self.own_places[part](self._at_rest)[0] for _, part, _ in goals}
        for g, part, v in goals:
            mouth, S = parts[part], self.rig({}, n)
            at = self.where(g, S, values) + np.stack([full(values.get(("head", ("by", g, i)), 0.0)) for i in range(3)], 1)
            low = np.clip((mouth[2] - at[:, 2]) / max(mouth[2] - food[2], 1e-6), 0.0, 1.0)
            off = np.sqrt(((at - food) ** 2 * np.array([1.0, 1.0, 0.0])).sum(-1) + 1e-12) / max(float(np.linalg.norm(mouth - food)), 1e-6)
            near = 1.0 - np.clip(off - .3, 0.0, 1.0)
            much = np.maximum(much, np.clip(full(v), 0.0, 1.0) * low * low * (3 - 2 * low) * near * near * (3 - 2 * near) * stands * (1.0 - full(steps.get(("held", ""), 0.0))))
        if down and np.ndim(said("eats")) + (np.ndim(said("eats")) == 0 and said("eats") != 0):
            to = "head", ("on", self._food, "mouth")
            values[to] = np.maximum(full(values.get(to, 0.0)), word * there)  # beside what a pose says of the same place
        return {"eats": much}

    @functools.cached_property
    def _food(self):
        return Goal("food")

    def _goes_down(self, out, values, steps, n, instead={}) -> tuple:
        """What those of its own words do that get to what they say by steps, or put limbs elsewhere (`card.Course`): their bones into `out`. What they say of limbs comes back,
        `{(limb, "move", "turn", "bends" or a bone's number): (n, 3)}` and how far that is said at all, `{limb: ...}`; and how far it is off its feet by them, as who lies is.
        `instead`: how far some of them go, whatever is said. Words that bring its hips down are each instead of the others: from one to the other it goes as far down as both say together,
        and by as much of each as is said of it."""
        ends, said, whole = {}, {}, self.card.body.get("hips")
        for name in self.card.courses:
            much = instead[name] if name in instead else values.get(("face", ("number", name)), 0.0) + steps.get(("word", name), 0.0)
            if np.ndim(much) or much != 0:
                said[name] = np.clip(np.broadcast_to(np.asarray(much, float), (n,)), 0.0, 1.0)
        others = [name for name in said if name != "eats" and self.card.courses[name].settles and self.card.courses[name].moves(whole)]  # eating is over by then (`_feeds`)
        both, puts = sum(said[name] for name in others) if len(others) > 1 else None, {}
        for name, much in said.items():
            course, share = self.card.courses[name], 1.0
            if both is not None and name in others:
                much, share = np.minimum(both, 1.0), much / np.maximum(both, 1e-9)
            for at, axis, v in course.at(much, n):
                v = v * share
                if isinstance(at, str):
                    add(out, [(at, axis, 1.0)], v, n)
                else:
                    row = ends.get(at)
                    if row is None:
                        row = ends[at] = np.zeros((n, 3))
                    row[:, axis] += v
                    if both is not None and name in others and at[1] == "move":
                        puts.setdefault((at[0], name), np.zeros((n, 3)))[:, axis] = v
            soon = np.minimum(said[name] * course.steps, 1.0)
            for limb in course.limbs:
                ends[limb] = np.maximum(ends.get(limb, 0.0), soon * soon * (3 - 2 * soon))
        shares = {name: said[name] / np.maximum(both, 1e-9) for name in others} if puts else {}
        for limb in dict.fromkeys(limb for limb, _ in puts):  # a foot that the one has elsewhere than the other steps there, and isn't pushed over the ground
            for i, a in enumerate(others):
                for b in others[:i]:
                    d = puts.get((limb, a), np.zeros((n, 3))) * shares[b][:, None] - puts.get((limb, b), np.zeros((n, 3))) * shares[a][:, None]
                    ends[limb, "move"][:, 2] += STEPS_OVER * 4 * np.sqrt(d[:, 0] ** 2 + d[:, 1] ** 2 + 1e-12)
        off = [said[name] for name in said if self.card.courses[name].settles and name != "eats"]
        lies = np.minimum(sum(off), 1.0) if off else 0.0
        return ends, lies

    def _others(self, out, values, n, steps={}, hung=None, ends={}):
        """Puts the limbs that only this figure has (`limbs.py`) where poses have them. `ends`: what its own words say of them (`_goes_down`)."""
        S, B, placed = self._so_far(out, n), self.rig.bones, set()
        full = lambda v: np.broadcast_to(np.asarray(v, float), (n,))  # noqa: E731
        for name, chain, after in self._by_turns(values):
            limb = chain.limb
            goals = [(w[1], full(v)) for (at, w), v in values.items() if at == name and isinstance(w, tuple) and w[0] == "on"]
            first, last = limb.bones[0], limb.bones[-1]
            if name in self.swinging and (hung is not None or ("hangs", (name, 0, 0)) in values):  # as far as nothing is said of it, it comes after the body
                S = self._so_far(out, n) if limbs.above(first, B) & placed else S
                top, above = S.matrix(first)[:, :3, 3], B[first]["parent"]
                way = T.unit(self._goes(S, last, chain.end) - top)
                if hung is not None:
                    hung[f"{name}, 0"] = np.concatenate([top, way], 1)
                if (thrown := self._thrown(name, way, values, n)) is not None:
                    A = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T if above else np.repeat(np.eye(3)[None], n, 0)
                    self._turn(out, first, np.swapaxes(A, 1, 2) @ thrown @ A)
                    placed |= {first}
            if not goals and not limb.stands:
                if limb.level:  # where the body has it, and upright all the same
                    S, up = self._so_far(out, n) if (limbs.above(last, B) | {last}) & placed else S, B[last]["parent"]
                    M, back = B[last]["rest"][:3, :3], S.matrix(up)[:, :3, :3] @ B[up]["rest"][:3, :3].T if up else np.repeat(np.eye(3)[None], n, 0)
                    out.pop(f"{last}|rotation_euler", None)
                    out[f"{last}|rotation_quaternion"] = T.to_quat(M.T @ np.swapaxes(back, 1, 2) @ _upright(S.matrix(last)[:, :3, :3] @ M.T) @ M)
                    if "rot_mode" in B[last]["props"]:
                        out[f"{last}|prop:rot_mode"] = np.zeros(n)
                    placed |= {last}
                continue
            if after & placed:  # it hangs from another that has been put somewhere, or goes to a place on one
                S = self._so_far(out, n)
            placed |= set(limb.bones)
            hangs, above = S.matrix(first)[:, :3, 3], B[first]["parent"]
            body = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T if above else np.repeat(np.eye(3)[None], n, 0)
            about = turned(*(full(values.get((name, k), 0.0)) for k in ("turn", "nod", "tilt"))) if any((name, k) in values for k in ("turn", "nod", "tilt")) else None
            total = sum((v for _, v in goals), 0.0 * np.ones(n))
            told = np.stack([full(values.get((name, ("bends", i)), 0.0)) for i in range(3)], 1) * (1, -1, 1)
            told = np.einsum("nij,nj->ni", body, told)
            # As far as nothing is said of it, it stands where it stands, or its end stays where the body has it.
            own = np.broadcast_to(np.asarray(chain.end, float), (n, 3)) if limb.stands else self._goes(S, last, chain.end)
            walks = {k: v for (part, k), v in steps.items() if part == name}
            if walks:
                own = own + np.stack([walks.get(k, 0.0) + 0.0 * total for k in "xyz"], 1)
            own = own + ends.get((name, "move"), 0.0)
            left = (1.0 - np.minimum(total, 1.0)) if name in ends else 0.0  # what its own words have of it, where no pose puts it somewhere
            if (name, "bends") in ends:
                told = told + left[:, None] * ends[name, "bends"]
            folds = chain.folds({k: ends[name, k] for k in range(chain.segments) if (name, k) in ends}, ends[name]) if name in ends else None
            holds = {g for g, _ in goals if (name, ("held", g, 0)) in values}

            def end_at(E):
                """Where its end goes, being turned by `E`: with what it holds that goes along."""
                to, far = 0.0, 0.0
                for g, v in [*goals, (None, np.maximum(1.0 - total, 0.0))]:
                    share = v / np.maximum(total, 1.0)
                    p = own
                    if g is not None:
                        by = np.stack([full(values.get((name, ("by", g, i)), 0.0)) for i in range(3)], 1)
                        by = by if about is None else np.einsum("nij,nj->ni", about, by)
                        p = self.where(g, S, values) + (by if round_ is None or (name, ("along", g)) not in values else np.einsum("nij,nj->ni", round_, by))
                        half = np.stack([full(values.get((name, ("half", g, i)), 0.0)) for i in range(3)], 1)
                        if limb.stands and not isinstance(g.at, str):
                            high = (float(chain.end[2]) - self.card.ground) * (1.0 - full(values[name, ("held", g, 3)]) if g in holds else 1.0)
                            p = p + half * np.array([0.0, 0.0, 1.0]) + np.stack([0.0 * total, 0.0 * total, high + 0.0 * total], 1)
                        elif not limb.stands:  # to the side of a thing that it comes from
                            d = T.unit(p - hangs)
                            p = p - d * np.sqrt(((d * half) ** 2).sum(-1) + 1e-12)[:, None]
                        if g in holds:
                            p = p - np.einsum("nij,nj->ni", E, np.stack([full(values[name, ("held", g, i)]) for i in range(3)], 1))
                    to, far = to + share[:, None] * p, far + share * np.linalg.norm(p - hangs, axis=1)
                if not limb.stands:  # round where it hangs and not through it
                    d = to - hangs
                    to = hangs + d * (far / np.maximum(np.linalg.norm(d, axis=1), 1e-9))[:, None]
                return to

            wrist = self.hand(name) if name in self.wrists and any((name, (k, 0)) in values for k in ("fingers", "palm")) else None

            round_ = self._goes_round(name, goals, np.maximum(total, 1.0), values, n)

            def held(E):
                """How its hand is turned, by itself so, as far as a pose says where fingers and palm go."""
                if wrist is None:
                    return E
                f, p = (np.stack([full(values.get((name, (k, i)), 0.0)) for i in range(3)], 1) * (1, -1, 1) for k in ("fingers", "palm"))
                F = E @ wrist.frame
                flat = np.clip(np.linalg.norm(p, axis=1), 0.0, 1.0) * (1 - np.clip(np.linalg.norm(f, axis=1), 0.0, 1.0))
                f, p = _else(f, F[:, :, 0]), _else(p, F[:, :, 2])
                E = _frame(f - p * (flat * (f * p).sum(-1))[:, None] * .999, p) @ wrist.frame.T
                return E if round_ is None else round_ @ E

            E = turned(walks.get("turn", 0.0) + 0.0 * total, walks.get("nod", 0.0) + 0.0 * total, 0.0 * total) if walks else _upright(body) if limb.level and not limb.stands else np.repeat(np.eye(3)[None], n, 0)
            if (name, "turn") in ends:
                E = T.from_euler(left[:, None] * ends[name, "turn"], "XYZ") @ E
            if limb.level and not limb.stands and not walks:  # as far as nothing is said of it, upright as its own bones turn it
                own_ = np.swapaxes(E, 1, 2) @ _upright(S.matrix(last)[:, :3, :3] @ B[last]["rest"][:3, :3].T)
                E = E @ T.about(2, (1.0 - np.minimum(total, 1.0)) * np.arctan2(own_[:, 1, 0], own_[:, 0, 0]))
            palm = limb.ends == "hand" and bool(numpy.abs(chain.palm).max() > 1e-9)

            def last_at(E):
                """And where its last joint does."""
                E = E if about is None else about @ E
                return end_at(E) - E @ chain.palm if palm else end_at(E)

            for _ in range(4 if (holds or palm) and not limb.stands else 1):  # how its end is turned goes by where it is
                turns = chain.bent(hangs, last_at(E), body, told, folds, ends[name] * left if name in ends else 0.0)
                E = E if limb.stands or limb.level else held(turns[-1])
            self.wants[name] = end_at(E if about is None else about @ E)
            if limb.ends:
                turns = [*turns, E if about is None else about @ E]
            self._closes(out, name, values, n)
            row = [last]
            while row[-1] != first:
                row.append(B[row[-1]]["parent"])
            was, k = body, -1
            for x in row[::-1]:
                k += x in limb.bones
                M = B[x]["rest"][:3, :3]
                out.pop(f"{x}|rotation_euler", None)
                out[f"{x}|rotation_quaternion"] = T.to_quat(M.T @ np.swapaxes(was, 1, 2) @ turns[k] @ M)
                if "rot_mode" in B[x]["props"]:
                    out[f"{x}|prop:rot_mode"] = np.zeros(n)
                was = turns[k]

    def _closes(self, out, name, values, n):
        """Closes the end of a limb of its own on what it has; the figure's own words for these bones then say nothing."""
        joints = {w[1:]: np.broadcast_to(np.asarray(v, float), (n,)) for (at, w), v in values.items() if at == name and isinstance(w, tuple) and w[0] == "joint"}
        if not joints or (hand := self.hand(name)) is None:
            return
        fits = np.broadcast_to(np.asarray(values.get((name, ("fitted",)), 0.0), float), (n,))
        for f, bones in hand.bones.items():
            for k, bone in enumerate(bones):
                e, q = out.pop(f"{bone}|rotation_euler", None), out.pop(f"{bone}|rotation_quaternion", None)
                if e is not None or q is not None:
                    q = T.to_quat(T.from_euler(e, "XYZ") if q is None else T.from_quat(q) if e is None else T.from_quat(q) @ T.from_euler(e, "XYZ"))
                    q = q * np.where(q[:, :1] < 0, -1.0, 1.0) * (1.0 - fits)[:, None] + fits[:, None] * np.array([1.0, 0.0, 0.0, 0.0])
                    out[f"{bone}|rotation_quaternion"] = q / np.maximum(np.linalg.norm(q, axis=1, keepdims=True), 1e-9)
                turn = joints.get((f, k), 0.0 * fits)[:, None] * hand.axes[f][k]  # one that is straight may be said by none
                if (f, k + len(bones)) in joints:  # to its side
                    turn = turn + joints[f, k + len(bones)][:, None] * T.unit(np.cross(hand.ways[f][k], numpy.cross(hand.along, hand.palm)))
                self._turn(out, bone, _rolled(turn))

    def _bends(self, out, S, bones, to, R, way, usual, n):
        """Bends a limb of plain bones so that its end is somewhere, turned by R from how it is at rest; its joint goes out to `way`, and at rest would to
        `usual`. The turn of the end about the lower half is shared along it, for a wrist doesn't twist by itself."""
        B = self.rig.bones
        a, b, c = (B[x]["rest"][:3, 3] for x in bones)
        L1, L2, first = np.linalg.norm(b - a), np.linalg.norm(c - b), S.matrix(bones[0])[:, :3, 3]
        d = to - first
        far = np.clip(np.linalg.norm(d, axis=1), abs(L1 - L2) * 1.0001 + 1e-6, (L1 + L2) * (1 - 1e-7))
        d = T.unit(d)
        hinge = T.unit(np.cross(way, d))
        up = np.cross(d, hinge)
        lean = np.arccos(np.clip((L1 ** 2 + far ** 2 - L2 ** 2) / (2 * L1 * far), -1, 1))[:, None]
        u = d * np.cos(lean) + up * np.sin(lean)
        v = T.unit(d * far[:, None] - u * L1)
        frame = lambda x, h: np.stack([x, h, np.cross(x, h)], -1)  # noqa: E731
        u0, v0 = T.unit(b - a), T.unit(c - b)
        h0 = lambda x: T.unit(np.cross(usual, x))  # noqa: E731
        upper, lower = frame(u, hinge) @ frame(u0, h0(u0)).T, frame(v, hinge) @ frame(v0, h0(v0)).T
        q = T.to_quat(np.swapaxes(lower, 1, 2) @ R)
        roll = 2 * np.arctan2(q[:, 1:] @ v0, q[:, 0])
        roll = (roll + np.pi) % (2 * np.pi) - np.pi
        chain = [bones[2]]
        while chain[-1] != bones[0]:
            chain.append(B[chain[-1]]["parent"])
        above = B[bones[0]]["parent"]
        was = S.matrix(above)[:, :3, :3] @ B[above]["rest"][:3, :3].T
        shares = dict(self.card.body.get("twist", {}))
        side = "left" if bones[0] == self.card.side(self.card.body.get("arm", ""), "left") else "right"
        shares = {self.card.side(k, side): v for k, v in shares.items()} if usual[1] > 0 else {}
        done, low = shares.get(bones[1], .5 if usual[1] > 0 and not shares else 0.0), False
        for x in chain[::-1]:
            low |= x == bones[1]
            if low and x != bones[1]:
                done += shares.get(x, 0.0)
            now = R if x == bones[2] else lower @ _spun(v0, roll * done) if low else upper
            M = B[x]["rest"][:3, :3]
            out.pop(f"{x}|rotation_euler", None)
            out[f"{x}|rotation_quaternion"] = T.to_quat(M.T @ np.swapaxes(was, 1, 2) @ now @ M)
            was = now

    @functools.cached_property
    def wrists(self) -> frozenset:
        """The limbs of its own that end in a hand which turns by itself, as a machine's arm does: poses say where its fingers and its palm go."""
        return frozenset(name for name, x in self.chains.items() if x.limb.ends == "hand")

    def arm_at(self, S, side, to=None) -> tuple | None:
        """Of a rig that stands so, for one moment: where a shoulder is, how long the upper and the lower arm, which way the elbow goes out by itself, with the hand somewhere near `to`, and the
        middle and the room of the head as a ball; None where the card names no such arm."""
        body, rest = self.card.body, self.rig.bones
        if not {"arm", "hand", "chest"} <= set(body):
            return None
        arm, *low, hand = (self.card.side(body[k], side) for k in ("arm", *(["forearm"] if "forearm" in body else []), "hand"))
        way = np.array([rest[b]["rest"][:3, 3] for b in (arm, *low, hand)])
        long = np.linalg.norm(np.diff(way, axis=0), axis=1)
        about = S.matrix(body["chest"])[0, :3, :3] @ rest[body["chest"]]["rest"][:3, :3].T
        out, other = (T.unit((about @ (v * (1.0 if side == "left" else -1.0, 1.0, 1.0)))[None]) for v in ELBOW)
        out = (out if to is None else _goes_out(out, other, T.unit((np.asarray(to, float) - S.matrix(arm)[0, :3, 3])[None])))[0]
        head, much = (0.0, 0.0, 0.0), 0.0
        if self._room is not None:
            last, middle, size = self._room
            head, much = self._goes(S, last, middle)[0], float(min(size))
        return S.matrix(arm)[0, :3, 3], float(long[0] if low else long[0] / 2), float(long[1] if low else long[0] / 2), out, np.asarray(head, float), much

    def back_at(self, S):
        """Which way the chest has its back in a rig that stands so, for one moment."""
        chest = self.card.body["chest"]
        return S.matrix(chest)[0, :3, :3] @ self.rig.bones[chest]["rest"][:3, :3].T @ np.array([0.0, 1.0, 0.0])

    def reach_at(self, S, side) -> tuple | None:
        """Where a shoulder is of a rig that stands so, for one moment, and how far from it a wrist comes; None where the card names no arm."""
        body, rest = self.card.body, self.rig.bones
        if not {"arm", "hand"} <= set(body):
            return None
        arm, *low, hand = (self.card.side(body[k], side) for k in ("arm", *(["forearm"] if "forearm" in body else []), "hand"))
        way = np.array([rest[b]["rest"][:3, 3] for b in (arm, *low, hand)])
        return S.matrix(arm)[0, :3, 3], .995 * float(np.linalg.norm(np.diff(way, axis=0), axis=1).sum()) * (1.0 if low else 1.01)

    def elbow_at(self, S, side):
        """Where an elbow is of a rig that stands so, for one moment; None where the card says nothing of the arm."""
        return None if (at := self.elbows_at(S, side)) is None else at[0]

    def elbows_at(self, S, side):
        """The same for all moments of it."""
        body = self.card.body
        if side in self.chains:
            bones = self.chains[side].limb.bones
            return S.matrix(bones[-2])[:, :3, 3] if len(bones) > 1 else None
        if (low := body.get("forearm")) is not None:
            return S.matrix(self.card.side(low, side))[:, :3, 3]
        if not {"arm", "elbow"} <= set(body):
            return None
        first, last, pole = (S.matrix(self.card.side(body[k], side))[:, :3, 3] for k in ("arm", "hand", "elbow"))  # it bends by itself, out to where that is
        rest = self.rig.bones
        half = .505 * float(np.linalg.norm(rest[self.card.side(body["hand"], side)]["rest"][:3, 3] - rest[self.card.side(body["arm"], side)]["rest"][:3, 3]))
        d = last - first
        long = (d * d).sum(-1)[:, None]
        out = pole - first - ((pole - first) * d).sum(-1)[:, None] / np.maximum(long, 1e-12) * d
        return (first + last) / 2 + out / np.maximum(np.sqrt((out * out).sum(-1)), 1e-9)[:, None] * np.sqrt(np.maximum(half * half - long / 4, 0.0))

    @functools.cached_property
    def arm_thick(self) -> float:
        """How thick a lower arm is with its sleeve, from its middle out."""
        body, B, P, out = self.card.body, self.rig.bones, self.points, []
        for side in ("left", "right"):
            a, b = (numpy.asarray(B[self.card.side(body[k], side)]["rest"], float)[:3, 3] for k in ("forearm" if "forearm" in body else "arm", "hand"))
            d = b - a
            if "forearm" not in body:
                a, d = a + d / 2, d / 2
            long = float(numpy.linalg.norm(d))
            on = (P - a) @ d / long ** 2
            far = numpy.linalg.norm(P - a - on[:, None] * d, axis=1)[(on > .15) & (on < .85)]
            far = far[far < .32 * long]
            out.append(float(numpy.quantile(far, .8)) if len(far) > 8 else .16 * long)
        return sum(out) / 2

    def _put(self, out, bone, at, R, n):
        """Has a control of the rig's own space stand somewhere."""
        M = self.rig.bones[bone]["rest"]
        out[f"{bone}|location"] = (at - M[:3, 3]) @ M[:3, :3]
        if R is not None:
            out[f"{bone}|rotation_quaternion"] = T.to_quat(M[:3, :3].T @ R)
            if "rot_mode" in self.rig.bones[bone]["props"]:
                out[f"{bone}|prop:rot_mode"] = np.zeros(n)

    def _aim(self, out, side, eye, at, H, n):
        """Has an eye look at a place: by a control that it looks at, or by its own turn in the head."""
        e = self.card.eyes
        if side not in self.card.balls and "aim" not in e:
            return None  # it looks by its shape keys
        if "aim" in e:
            return self._put(out, self.card.side(e["aim"], side), at, None, n)
        yaw, pitch = toward(np.einsum("nji,nj->ni", H, at - eye))
        m = e.get("moves", 1.0)  # drawn-like faces with flat eyes turn them by less
        self._turn(out, self.card.balls[side], turned(yaw * m, pitch * m, 0.0))

    def eye(self, S, side):
        """The middle of an eye: its bone's place, or the one that the card gives."""
        e = self.card.eyes
        if "bone" in e:
            return S.matrix(self.card.side(e["bone"], side))[:, :3, 3]
        return self._goes(S, e[side][0], np.array(e[side][1:], float))

    def _before(self, limb, S, stands, sits):
        """From where a foot stands to under the knee of one who sits, as far as it does. Where the knee is over it as it is, a foot stays all the while."""
        side = limb.split(" ")[0]
        hip = S.matrix(self.card.side(self.card.body["leg"], side))[:, :3, 3]
        rest = self.rig.bones[self.card.side(self.card.body["leg"], side)]["rest"][:3, 3]
        H = S.matrix(self.card.body["hips"])[:, :3, :3] @ self.rig.bones[self.card.body["hips"]]["rest"][:3, :3].T
        ahead = H @ np.array([0.0, -.46 * float(np.linalg.norm(np.asarray(rest - stands, float))), 0.0])
        return (np.clip(8 * sits, 0.0, 1.0)[:, None] * (hip - rest) + sits[:, None] * ahead) * np.array([1.0, 1.0, 0.0])

    def _drawn_back(self, S, much, stands):
        """Where a foot goes that is drawn back `much`, in legs: it is lifted on its way, by one who walks as the walk has it."""
        H = S.matrix(self.card.body["hips"])[:, :3, :3] @ self.rig.bones[self.card.body["hips"]]["rest"][:3, :3].T
        back = (H @ np.array([0.0, 1.0, 0.0])) * np.array([1.0, 1.0, 0.0])
        return (DRAWN[0] * much)[:, None] * back + (DRAWN[1] * 4 * much * (1.0 - much) * stands)[:, None] * np.array([0.0, 0.0, 1.0])

    @functools.cached_property
    def _room(self):
        """The room that its head takes from a hand: the bone it goes with, its middle at rest and half its size, a hand's own thickness with it; None for one
        whose head and hands its card doesn't name."""
        c, B = self.card, self.rig.bones
        if not {"head", "hand", "chest"} <= set(c.body):
            return None
        last = c.body["head"][-1][0]
        x, y, low = numpy.asarray(B[last]["rest"], float)[:3, 3]
        skin = self.points
        skin = skin[skin[:, 2] > low]
        over = skin[numpy.hypot(skin[:, 0] - x, skin[:, 1] - y) < .3 * (low - float(numpy.asarray(B[c.body["chest"]]["rest"], float)[2, 3]))]
        if len(over) < 8:
            return None
        tall = float(over[:, 2].max()) - low
        skin = skin[(abs(skin[:, 0] - x) < .6 * tall) & (abs(skin[:, 1] - y) < .8 * tall) & (skin[:, 2] < low + 1.02 * tall)]  # and not what it carries beside it
        wide = float(numpy.quantile(abs(skin[:, 0] - x), .97))
        near = skin[abs(skin[:, 0] - x) < wide]
        front, high = float(near[:, 1].min()), float(near[:, 2].max())
        thick = .10 * float(numpy.linalg.norm(numpy.asarray(B[c.side(c.body["hand"], "left")]["rest"], float)[:3, 3] - numpy.asarray(B[c.side(c.body["arm"], "left")]["rest"], float)[:3, 3])) if "arm" in c.body else 0.0
        return last, numpy.array([x, front + 1.1 * wide, (low + high) / 2]), numpy.array([wide, 1.1 * wide, (high - low) / 2]) + thick

    @functools.cached_property
    def trunk(self) -> list:
        """The body from its hips to its shoulders, which its arms keep out of, as balls: `[(a bone, where at rest, how large)]`; the last two are the shoulders."""
        c, B = self.card, self.rig.bones
        if not {"hips", "chest", "arm"} <= set(c.body):
            return []
        at = lambda b: numpy.asarray(B[b]["rest"], float)[:3, 3]  # noqa: E731
        a, b = (at(c.side(c.body["arm"], side)) for side in ("left", "right"))
        low, high, middle, half = float(at(c.body["hips"])[2]), float((a[2] + b[2]) / 2), (a + b) / 2, abs(float(a[0] - b[0])) / 2
        out, P = [], self.points
        if not high - low > .3 * half:
            return []
        for k in range(4):
            z = low + (k + .5) / 4 * (high - low)
            skin = P[(abs(P[:, 2] - z) < .15 * (high - low)) & (abs(P[:, 0] - middle[0]) < .9 * half) & (abs(P[:, 1] - middle[1]) < 1.5 * half)]
            if len(skin) < 12:
                continue
            front, back = numpy.quantile(skin[:, 1], (.02, .98))
            wide, deep = min(float(numpy.quantile(abs(skin[:, 0] - middle[0]), .92)), .85 * half), float(back - front) / 2
            r = min(deep, wide)  # one, or two beside each other or one before the other
            for by in (0.0,) if max(deep, wide) < 1.1 * r else (r - max(deep, wide), max(deep, wide) - r):
                out.append((c.body["chest" if k else "hips"], numpy.array([middle[0] + by * (wide > deep), (front + back) / 2 + by * (deep >= wide), z]), r))
        # From shoulder to shoulder, under the neck: an arm would go through there to what is on the other side.
        skin = P[(abs(P[:, 2] - high) < .15 * half) & (abs(P[:, 0] - middle[0]) < .3 * half) & (abs(P[:, 1] - middle[1]) < 1.5 * half)]
        front, back = numpy.quantile(skin[:, 1], (.04, .96)) if len(skin) >= 12 else middle[1] + numpy.array([-.5, .5]) * half
        out.append((c.body["chest"], numpy.array([middle[0], (front + back) / 2, high]), min(float(back - front) / 2, .65 * half)))
        return [*out, *((c.body["chest"], p, .4 * half) for p in (a, b))]

    def trunk_at(self, S, side) -> list:
        """The same of a rig that stands so, for one moment, but for the shoulder that the arm on a side has itself: `[(where, how large)]`."""
        its = self.trunk[:-2] + self.trunk[-1 if side == "left" else -2:][:1]
        return [(self._goes(S, bone, p)[0], r) for bone, p, r in its]

    @functools.cached_property
    def _leg(self):
        """How long a leg is, foot to hip, as it stands; without legs by those names, of what it stands on, or as high as its hips are."""
        if not {"leg", "foot"} <= set(self.card.body):
            return min((float(x.top[2] - x.end[2]) for x in self.legs), default=max(float(self.rig.bones[self.card.body["hips"]]["rest"][2, 3]), 1e-3) if "hips" in self.card.body else 1.0)
        at = [self.rig.bones[self.card.side(self.card.body[k], "left")]["rest"][2, 3] for k in ("leg", "foot")]
        return float(at[0] - at[1])

    @functools.cached_property
    def _trunk_long(self) -> float:
        """From the hips to where its arms begin, or its head, or half as long as it is."""
        B, c = self.rig.bones, self.card
        size = float(numpy.ptp(numpy.array(self.size, float), 0).max())
        ends = [c.side(c.body[k], "left") if k == "arm" else c.body[k] if k != "head" else c.body[k][0][0] for k in ("arm", "head", "chest") if k in c.body]
        if "hips" not in c.body or not ends:
            return .5 * size
        return max(float(numpy.linalg.norm((B[ends[0]]["rest"][:3, 3] - B[c.body["hips"]]["rest"][:3, 3])[1:])), .1 * size)

    @functools.lru_cache(None)
    def _thigh(self, side):
        """How long an upper leg is and a lower one, and how thick the former is before its middle; None where there is no such leg."""
        c, B = self.card, self.rig.bones
        if not {"leg", "foot"} <= set(c.body):
            return None
        at = [numpy.asarray(B[c.side(c.body[k], side)]["rest"], float)[:3, 3] for k in ("leg", "shin", "foot") if k in c.body]
        hip, knee, foot = at if len(at) == 3 else (at[0], (at[0] + at[1]) / 2, at[1])
        mid, long = (hip + knee) / 2, float(numpy.linalg.norm(knee - hip))
        skin = self.points
        near = skin[(abs(skin[:, 2] - mid[2]) < .12 * long) & (abs(skin[:, 0] - mid[0]) < .10 * long) & (abs(skin[:, 1] - mid[1]) < .5 * long)]
        return long, float(numpy.linalg.norm(foot - knee)), float(mid[1] - near[:, 1].min()) if len(near) else .2 * long

    def _lap(self, side, S, sits):
        """Where the wrist of a hand is that lies on its thigh as it sits, which way the fingers go, and where the palm looks."""
        c, x = self.card, 1.0 if side == "left" else -1.0
        long, shin, thick = self._thigh(side)
        stands = self.rig.bones[c.side(c.body["foot"], side)]["rest"][:3, 3]
        hip = S.matrix(c.side(c.body["leg"], side))[:, :3, 3]
        foot, _ = riding.hangs(self, side, S, stands + self._before(f"{side} foot", S, stands, sits), sits, 0.0)
        fore = T.unit(foot + np.array([0.0, 0.0, shin]) - hip)
        up = np.array([0.0, 0.0, 1.0])
        up = T.unit(up - fore * fore[:, 2:])
        across = np.cross(up, fore)  # to its right
        return hip + fore * (.48 * long) + up * (thick + .03 * long), T.unit(fore + .22 * x * across), -T.unit(up + .15 * x * across)

    def _knee(self, side, S, sits, steps):
        """The same of a hand that lies on the knee of one who squats, and how much it does: from a third of a leg down on, and not of one who walks."""
        x = 1.0 if side == "left" else -1.0
        hip, foot = (self.card.side(self.card.body[k], side) for k in ("leg", "foot"))
        long, shin, thick = self._thigh(side)
        at, stands = S.matrix(hip)[:, :3, 3], self.rig.bones[foot]["rest"][:3, 3]
        n = len(at)
        down = (float(self.rig.bones[hip]["rest"][2, 3]) - at[:, 2]) / self._leg
        lies = np.clip((down - ON_KNEE[0]) / ON_KNEE[1], 0.0, 1.0) * (1.0 - steps.get(("held", ""), 0.0)) * (1.0 - (np.clip(6 * sits, 0.0, 1.0) if sits is not None else 0.0))
        to = stands + np.stack([steps.get((f"{side} foot", k), 0.0) + 0.0 * down for k in "xyz"], 1) - at
        far = np.sqrt((to * to).sum(-1) + 1e-12)
        to = to / far[:, None]
        H = S.matrix(self.card.body["hips"])[:, :3, :3] @ self.rig.bones[self.card.body["hips"]]["rest"][:3, :3].T
        ahead = T.unit(H @ np.array([.10 * x, -1.0, 0.0]) + np.array([.10 * x, -1.0, 0.0]))
        ahead = T.unit(ahead - to * (ahead * to).sum(-1)[:, None])
        cos = np.clip((long * long + far * far - shin * shin) / (2 * long * far), -1.0, 1.0)
        fore = to * cos[:, None] + ahead * np.sqrt(1.0 - cos * cos + 1e-9)[:, None]
        up = T.unit(np.array([0.0, 0.0, 1.0]) - fore * fore[:, 2:] + 1e-6 * ahead)
        across = np.cross(up, fore)
        return at + fore * (.80 * long) + up * (.8 * thick + .03 * long), T.unit(fore + .3 * x * across - .3 * up), -T.unit(up + .15 * x * across), (lies * lies * (3 - 2 * lies))[:, None]

    def where(self, goal: Goal, S, values: Mapping, n=None):
        """A goal's place in the figure's own space, for each moment."""
        if isinstance(goal.at, str):
            return self.own_places[goal.at](S)
        p = np.stack([values["place", (goal, i)] for i in range(3)], -1) if callable(goal.at) else np.asarray(goal.at, float)
        A, b = self._to_own
        p = np.broadcast_to((p - b) @ A.T, (S.n if n is None else n, 3))
        for name in goal.own:  # what goes with a part of its own body, as that then is
            if ("place", (goal, name, "has")) in values:
                bone, at = self.goes_with(name)
                M = S.matrix(bone)
                full = lambda i: np.broadcast_to(np.asarray(values["place", (goal, name, i)], float), (len(p),))  # noqa: B023, E731
                there = np.einsum("nij,nj->ni", M[:, :3, :3] @ self.rig.bones[bone]["rest"][:3, :3].T, np.stack([full(i) for i in range(3)], 1)) + self._goes(S, bone, at)
                p = p + full("has")[:, None] * (there - p)
        return p

    # -- looks -----------------------------------------------------------------------------
    def middle(self, S):
        """Where the eyes' middle is and how the head stands before it turns of itself."""
        mid = sum(self.eye(S, s) for s in ("left", "right")) / 2
        first = self.card.body["head"][0][0]
        return mid, S.matrix(first)[:, :3, :3] @ self.rig.bones[first]["rest"][:3, :3].T

    def way_to(self, goal, S, values):
        """The direction from between the eyes to a goal, and for none straight ahead."""
        mid, frame = self.middle(S)
        return frame @ np.array([0, -1., 0]) if goal is None else T.unit(self.where(goal, S, values) - mid)

    @staticmethod
    def _looked_at(values, which):
        """How much of the head, or of the trunk, is on each thing looked at, by the thing and how much of the way there it goes."""
        return {w[1:]: v for (name, w), v in values.items() if name == "gaze" and isinstance(w, tuple) and w[0] == which}

    @staticmethod
    def _stays_on(values, goal, share, which="stays", aside=0.0):
        """The share of a look that the head has by now: the longer it looks at a thing, the more, but at one far round `aside`, where the eyes stay in their corners. `which`: "stayed" is the body's, where that stays behind as the head goes on."""
        held = values.get(("gaze", (which, goal)), values.get(("gaze", ("stays", goal))))
        if held is None:
            return share
        more = np.minimum(share * (1.0 + STAYS_ON * np.clip(held, 0.0, 1.0)), max(share, 1.0))
        return share + (more - share) * np.clip((IN_THE_CORNER[0] - np.abs(aside)) / IN_THE_CORNER[1], 0.0, 1.0)

    def _off_lips(self, goal, S, values):
        """How much a head nods to what it looks at: not to what is at its own lips."""
        if "mouth" not in self.own_places:
            return 1.0
        mid, _ = self.middle(S)
        far = np.linalg.norm(self.where(goal, S, values) - mid, axis=1) / np.maximum(np.linalg.norm(self.own_places["mouth"](S) - mid, axis=1), 1e-6)
        x = np.clip((far - AT_LIPS[0]) / (AT_LIPS[1] - AT_LIPS[0]), 0.0, 1.0)
        return x * x * (3.0 - 2.0 * x)

    def _in_sight(self, goal, S, values):
        """How much of a look there is at a thing that may have come too near and too far round to be seen: at one's ear, at the nape, on one's own hat."""
        if goal is None or "mouth" not in self.own_places:
            return np.ones(S.n)
        mid, frame = self.middle(S)
        to = np.einsum("nji,nj->ni", frame, self.where(goal, S, values) - mid)
        far = np.sqrt((to * to).sum(1) + 1e-12)
        aside, back, up = np.abs(to[:, 0]) / far, to[:, 1] / far, np.maximum(to[:, 2], 0.0) / far
        ease = lambda x, a, b: (x := np.clip((x - a) / (b - a), 0.0, 1.0)) * x * (3.0 - 2.0 * x)  # noqa: E731
        near = 1.0 - ease(far / np.maximum(np.linalg.norm(self.own_places["mouth"](S) - mid, axis=1), 1e-6), *AT_ONES_HEAD)
        return 1.0 - near * ease(.5 * aside + back + .6 * up, OUT_OF_SIGHT[0], sum(OUT_OF_SIGHT))

    def _asks(self, S, goal, values, stands):
        """How far aside and up what is looked at lies from where the chest looks, and how much of that it gives up, since it is behind its back."""
        a, b = toward(np.einsum("nji,nj->ni", self.middle(S)[1], self.way_to(goal, S, values)))
        round_ = np.arccos(np.clip(np.cos(a) * np.cos(b), -.9999, .9999))
        begins, wholly = (x + (y - x) * stands for x, y in zip(BEHIND, BEHIND_IT))
        there = 1.0 - np.clip((round_ - begins) / (wholly - begins), 0.0, 1.0)
        either = 1.0 - np.clip((np.abs(a) - EITHER_WAY[0]) / EITHER_WAY[1], 0.0, 1.0)
        side = values.get(("gaze", ("round", goal)))
        if side is None:
            there = there * either
        else:  # which way round it looks there is settled, and it is not in doubt before that is far too far
            side = side + 0.0 * a
            way = np.where(side > .5, 1.0, np.where(side < -.5, -1.0, 0.0))
            on = a * way
            on = np.where(on < -BACK_ROUND[0] - BACK_ROUND[1], on + 2 * math.pi, on)
            a = np.where(way == 0.0, a, on * way)
            free = 1.0 - np.clip((on - ON_ROUND[0]) / ON_ROUND[1], 0.0, 1.0) - np.clip((-BACK_ROUND[0] - on) / BACK_ROUND[1], 0.0, 1.0)
            all_ = np.clip(1.2 * stands - .2, 0.0, 1.0)
            there = np.where(way == 0.0, there * either, free * (there + all_ * all_ * (3 - 2 * all_) * (1.0 - there)))
        return a, b, there * there * (3 - 2 * there) * self._in_sight(goal, S, values)

    def _turns_there(self, own, share, a, there, reach):
        """How far a head goes to look aside by `a`: its share of the way, over how it is posed, so that who shakes its head at somebody shakes it and the eyes stay; and all
        that the eyes don't reach from there."""
        goes = own + share * there * a
        low, high = reach if np.ndim(reach) else (reach, reach)
        return goes + _over(there * (a - goes), low, high)

    def _comes_round(self, out, head, values, n, stands, goes):
        """Has the trunk come along where a look goes further round than a neck does: the chest, and the hips of one that stands. Later than the head, by `("gaze", ("body",
        goal, share))`. What each look asks for comes back, how far the trunk has come, and how much of each look there is with how far the hips go for it, and would if
        it didn't walk."""
        goals, body = self._looked_at(values, "head"), self._looked_at(values, "body")
        S, seen, walks = self._so_far(out, n), {}, ("walk", ("held", "")) in values
        for g, share in dict.fromkeys([*goals, *body]):
            if g is not None:
                seen[g] = self._asks(S, g, values, stands)
        held = 0.0  # a hand that is on something holds back
        for hand in self._controls.hands:
            on = sum((np.asarray(v, float) for (name, w), v in values.items() if name == hand and isinstance(w, tuple) and w[0] == "on" and not isinstance(w[1].at, str)), 0.0 * np.ones(n))
            held = np.maximum(held, np.clip(on, 0.0, 1.0))
        turns_, rows = "foot" in self.card.body and "hips" in self.card.body, []
        for (g, share), w in (body or goals or {(None, 0.0): 1.0}).items():
            wishes = lambda seen, g=g, share=share: self._turns_there(0.0, self._stays_on(values, g, share, "stayed", seen[0]), seen[0], seen[2], self.reach[0])  # noqa: E731
            wish = head[:, 0] if g is None else wishes(seen[g])
            far, way = np.abs(wish), wish / np.sqrt(wish * wish + .01)
            near, hips = np.minimum(far, TURNS), COMES[1][1] * _past(far, COMES[1][0])
            standing_ = lambda far: STANDS_AND_LOOKS[1][0] * far + STANDS_AND_LOOKS[1][2] * _past(far, STANDS_AND_LOOKS[1][1])  # noqa: E731
            hips = hips + stands * (standing_(far) - hips)
            all_, way_ = hips, way
            if walks and g is not None and turns_:  # for its feet it goes on standing until they are lifted, however it looks there as it walks
                far_ = wishes(self._asks(S, g, values, 1.0))
                all_, way_ = standing_(np.abs(far_)), far_ / np.sqrt(far_ * far_ + .01)
            if g is not None and turns_:
                near_ = self._at_its_heels(g, S, values)
                hips, all_ = (v + near_ * (_up_to(v, STAYS_PUT) - v) for v in (hips, all_))
            chest = ALONG[0] * near * near / (near + ALONG[1]) + (1 - .2 * held) * COMES[0][1] * _past(far, COMES[0][0]) + OVER_ITS_SHOULDER[0] * (1 - stands) * hips
            chest = way * (chest + stands * ((1 - .2 * held) * (STANDS_AND_LOOKS[0][0] * far + STANDS_AND_LOOKS[0][2] * _past(far, STANDS_AND_LOOKS[0][1])) - chest))
            rows.append((w, chest, way * hips * (stands * (1 - .4 * held) if turns_ else 0.0), way * hips * (1 - .4 * held), way_ * all_ * (1 - .4 * held)))
        if not goes or "chest" not in self.card.body:
            return seen, 0.0, None
        chest, hips = (sum(row[0] * row[k] for row in rows) for k in (1, 2))
        for bone, share in self.card.shares["chest"]:
            self._turn(out, bone, T.about(2, share * chest))
        if turns_:
            hips = hips + OVER_ITS_SHOULDER[1] * np.asarray(values.get(("walk", ("held", "")), 0.0), float) * sum(row[0] * row[3] for row in rows)
            self._turn(out, self.card.body["hips"], T.about(2, hips))
        return seen, chest + hips, [(w, h, all_) for w, _, h, _, all_ in rows] if turns_ else None

    def _at_its_heels(self, goal, S, values):
        """How much a thing is right by its feet, as the seat is before which somebody stands: 1 of what is there, 0 of what is a step away."""
        x = np.clip((np.linalg.norm(self.where(goal, S, values)[:, :2], axis=1) / self._leg - AT_ITS_HEELS[0]) / (AT_ITS_HEELS[1] - AT_ITS_HEELS[0]), 0.0, 1.0)
        return 1.0 - x * x * (3.0 - 2.0 * x)

    def _stands_on(self, goal) -> bool:
        """Whether a place is one of its own that stays where it is, as a card has its footholds."""
        return isinstance(goal.at, str) and goal.at in self.card.places and not self.card.places[goal.at][0]

    def _feet_free(self, values, legs, n) -> dict:
        """How much of each foot is on the ground where it stands, and may turn there and lift its heel, by its leg's side: not one that a pose has put on something."""
        return {leg.side: 1.0 - np.clip(sum((np.asarray(v, float) for (name, w), v in values.items() if name == leg.name and isinstance(w, tuple) and w[0] == "on" and not self._stands_on(w[1])), 0.0 * np.ones(n)), 0.0, 1.0) for leg in legs}

    def _steps_round(self, out, ways, posed, values, steps, rests=0.0, lie=None):
        """The feet of one who stands, and the hips over them: how far each leg carries (`rests`, 1 on the left one) and where the other foot is set meanwhile (`standing.py`); and
        as its hips turn, for looks of which there is so much each and for which they go so far (`ways`: and for the feet, which a walk takes over from where they stand, each as it steps), and as they are `posed`. A little way round, the foot behind turns on its
        ball and its heel comes up. Further round it takes two steps, one after the other: the foot that it turns to first, and each with the weight over the other one. As steps on
        top of those of a walk."""
        legs, n = [leg for leg in self.legs if leg.name in self._controls.feet], len(posed)
        if "hips" not in self.card.body:
            return steps
        rests = rests * np.ones(n)
        lean = lambda by: np.stack([RESTS[0] * self._leg * by, 0.0 * by, -RESTS[1] * self._leg * by * by], 1)  # noqa: E731
        tilts = lambda by: [self._turn(out, bone, turned(0.0 * by, 0.0 * by, by * RESTS[2] * share)) for bone, share in self.card.shares.get("hips", ())]  # noqa: E731
        if len(legs) != 2:
            tilts(rests)
            self._shift(out, self.card.body["hips"], lean(rests))
            return steps
        out_, free = dict(steps), self._feet_free(values, legs, n)
        both, ends = free[0] * free[1], {leg.side: np.array([leg.end[0], leg.end[1], 0.0]) for leg in legs}
        rows = []
        whole = np.clip(1.0 - steps.get(("held", ""), 0.0), 0.0, 1.0)  # how much of the hips' way there is as it walks
        ways = [(np.clip(np.broadcast_to(np.asarray(w, float), (n,)), 0.0, 1.0), h) for w, _, h in ways]
        all_, turned_ = sum((w * h for w, h in ways), 0.0 * posed), sum((w for w, _ in ways), 0.0 * posed)
        for w, h in ways:
            u = np.clip((w - .12) / .76, 0.0, 1.0)
            left = .5 + .5 * h / np.sqrt(h * h + 1e-4)  # as far as it turns to its left, that is the foot it turns to
            size, way = np.abs(h), h / np.sqrt(h * h + 1e-4)
            q, one = np.clip((size - STEPS[0]) / STEPS[1], 0.0, 1.0), _up_to(size, ONE_FOOT)
            q, q2 = (x * x * (3 - 2 * x) * both for x in (q, np.clip((size - one - SECOND[0]) / SECOND[1], 0.0, 1.0)))
            to, behind = (v[:, None] * ends[0] + (1 - v)[:, None] * ends[1] for v in (left, 1 - left))
            to_ = behind + np.einsum("nij,nj->ni", T.about(2, q * one * way), to - behind)  # the first foot round the one that stands
            behind_ = to_ + np.einsum("nij,nj->ni", T.about(2, q2 * (size - one) * way), behind - to_)  # and that round it
            goes = {0: left[:, None] * (to_ - to) + (1 - left)[:, None] * (behind_ - behind), 1: (1 - left)[:, None] * (to_ - to) + left[:, None] * (behind_ - behind)}
            more = h - (all_ - w * h) / np.maximum(turned_ - w, .02)  # which way it turns as this look comes, seen from what else there is
            rows.append((u * u * (3 - 2 * u), h, {0: left * q + (1 - left) * q2, 1: (1 - left) * q + left * q2}, goes, w, more / np.sqrt(more * more + .01)))

        def shares(side, long):
            """How much of each look a foot has gone, in a step that is `long` a part of the turn: sooner the foot that is on the side it turns to."""
            sign = 1.0 if side == 0 else -1.0
            v = [np.clip((w - .5 + FIRST_STEP * sign * way) / long + .5, 0.0, 1.0) for *_, w, way in rows]
            v = [x * x * (3 - 2 * x) + 1e-3 * row[4] for x, row in zip(v, rows)]
            all_ = sum(v)
            return [x / np.maximum(all_, 1e-6) for x in v]

        up, over, at, turns, stays = {}, {}, {}, {}, {}
        for leg in legs:
            side = leg.side
            far = [q[side] * h * ROUND for _, h, q, *_ in rows]
            v, wide = shares(side, ONE_STEP), shares(side, ONE_OVER)
            at[side] = sum((x[:, None] * row[3][side] for x, row in zip(v, rows)), np.zeros((n, 3)))
            turns[side] = sum((x * f for x, f in zip(v, far)), 0.0 * posed)
            on_way = lambda v, far=far: sum((x * np.abs(f - sum(y * g for y, g in zip(v, far))) for x, f in zip(v, far)), 0.0 * posed)  # noqa: E731  none as it stands, here or there
            stays[side] = 1.0 - steps.get((leg.name, "looks"), 0.0)  # what of it is not a walk's yet
            up[side], over[side] = stays[side] * np.tanh(2.5 * on_way(v)), stays[side] * np.tanh(5.0 * on_way(wide))
        turning = 1.0 - (1.0 - over[0]) * (1.0 - over[1])
        for leg in legs:
            side = leg.side
            to = sum((u * (h * whole + posed) * (1.0 - q[side]) for u, h, q, *_ in rows), 0.0 * posed) * (-1.0 if side == 0 else 1.0)  # past 0, it is the foot behind
            behind, before = (much * _past(np.maximum(sign * to, 0.0), begins) for sign, (begins, much) in zip((1.0, -1.0), PIVOTS))
            on_ball, high = free[side] * (behind + before) * (-1.0 if side == 0 else 1.0) * to / np.sqrt(to * to + 1e-4), free[side] * HEEL * np.tanh(behind)
            ball = np.array([0.0, -leg.ball, leg.low - float(leg.end[2])])
            if lie is not None:
                lie[leg.name] = float(at[side][0, 0]), float(at[side][0, 1]), float(turns[side][0])
            at[side] = stays[side][:, None] * at[side] if np.ndim(stays[side]) else stays[side] * at[side]
            turn, z, nod = stays[side] * turns[side], STEP_UP * self._leg * up[side], -TIP_HANGS * up[side]
            if ("gaze", ("stands", SIDES[side], "x")) in values:  # where it is set as the other leg carries: in the hips' own directions, and by the walk's steps as long as it walks
                own = free[side] * (1.0 - steps.get((leg.name, "own"), 0.0))
                x, y, out_turn, lift = (own * np.broadcast_to(np.asarray(values["gaze", ("stands", SIDES[side], k)], float), (n,)) for k in standing.FEET)
                at[side] = at[side] + self._leg * np.einsum("nij,nj->ni", T.about(2, turn), np.stack([x, y, 0.0 * x], 1))
                turn, z, nod = turn + out_turn, z + self._leg * lift * (1.0 - turning), nod - 5.0 * lift * (1.0 - turning)
            p = at[side] + ball - np.einsum("nij,j->ni", turned(on_ball + turn, -high, 0.0 * high), ball) + np.einsum("nij,j->ni", turned(turn, 0.0 * high, 0.0 * high), ball) - ball
            for k, v in {**dict(zip("xyz", (p[:, 0], p[:, 1], p[:, 2] + z))), "turn": turn + on_ball, "nod": -high + nod, "toes": high}.items():
                out_[leg.name, k] = steps.get((leg.name, k), 0.0) + v
        hips = sum((u[:, None] * (goes[0] + goes[1]) / 2 for u, _, _, goes, *_ in rows), np.zeros((n, 3)))
        apart = ends[0] + at[0] - ends[1] - at[1]
        hips = (whole * np.ones(n))[:, None] * (hips + (OVER_IT / 2 * (over[1] - over[0]))[:, None] * apart * np.array([1.0, 1.0, 0.0]))
        rests = rests * (1.0 - turning)
        tilts(rests)
        hips = hips + np.einsum("nij,nj->ni", T.about(2, all_ * whole), lean(rests))
        self._shift(out, self.card.body["hips"], hips - (DOWN_FOR_IT * self._leg * turning)[:, None] * np.array([0.0, 0.0, 1.0]))
        return out_

    def _follows(self, out, head, values, n, seen, came, goes=True):
        """How the head is turned with what the eyes look at, over how it is posed: on a trunk that has `came` round by so much for what is `seen` (`_comes_round`)."""
        S, yaw, pitch = self._so_far(out, n), 0.0, 0.0
        for (g, share), w in (self._looked_at(values, "head") or {(None, 0.0): 1.0}).items():
            if g is None:
                a, b = head[:, 0] - came, head[:, 1]
            else:
                asks, _, there = seen[g]
                a, b, _ = self._asks(S, g, values, 1.0)
                off = a - asks + came
                a = asks - came + np.arctan2(np.sin(off), np.cos(off))  # the same way round as the trunk went
                share = self._stays_on(values, g, share, "stays", asks)
                a = self._turns_there(head[:, 0], share, a, there, self.reach[0])
                b = self._turns_there(head[:, 1], share, _within(b, *NODS_TO), there * self._off_lips(g, S, values), (self.reach[2], self.reach[1]))
            yaw, pitch = yaw + w * a, pitch + w * b
        sway = [values.get(("gaze", ("sway", i)), 0.0) for i in range(3)]
        yaw = _within(yaw, TURNS, TURNS)
        on, body = self._looked_at(values, "head"), self._looked_at(values, "body")  # as far as the trunk is told to come along with what the head is on
        of = lambda rows, goal: sum((v for (g, _), v in rows.items() if g == goal), 0.0)  # noqa: E731
        looks = [np.minimum(of(on, g), of(body or on, g)) for g in {g: None for g, _ in on if g is not None}]
        if goes and "chest" in self.card.body and looks:  # what else the trunk does, for a hand that is out before it, may have it turned away from there: no neck makes up for all of that
            over = np.clip(sum(looks), 0.0, 1.0) * yaw / np.sqrt(yaw * yaw + 1e-4) * _past(np.sqrt(yaw * yaw + 1e-4), WRY[0]) * WRY[1]
            for bone, share in self.card.shares["chest"]:
                self._turn(out, bone, T.about(2, share * over))
            yaw = yaw - over
        leans = -(self.middle(S)[1] @ np.array([0.0, -1.0, 0.0]))[:, 2]  # turned aside on a body that leans, a head would lie on its shoulder
        return np.stack([yaw + sway[0], pitch + sway[1], head[:, 2] + sway[2] - LEVEL * np.arctan(np.sin(yaw) * leans)], 1)

    def _look(self, out, values, n):
        """Aims the eyes. What the lids and a face's own controls do with it comes back."""
        goals = {w[1]: v for (name, w), v in values.items() if name == "gaze" and isinstance(w, tuple) and w[0] == "eyes"} or {None: 1.0}
        c, S = self.card, self._so_far(out, n)
        mid, _ = self.middle(S)
        last = c.body["head"][-1][0]
        H = S.matrix(last)[:, :3, :3] @ self.rig.bones[last]["rest"][:3, :3].T
        to, far = 0.0, 0.0
        for g, w in goals.items():
            w = (w * np.ones(n))[:, None]
            d = H @ np.array([0, -1., 0]) if g is None else self.where(g, S, values) - mid
            r = np.linalg.norm(d, axis=1, keepdims=True) if g is not None else 1.5
            d, seen = T.unit(d), self._in_sight(g, S, values)
            if g is not None:  # what is too near and too far round to be seen the eyes let go of by the angle that they are turned: two ways halfway between which there is none are not summed
                a, b = toward(np.einsum("nji,nj->ni", H, d))
                behind = np.clip((np.abs(a) - 2.2) / .9, 0.0, 1.0)
                keeps = seen * (1.0 - (1.0 - seen ** 4) * behind * behind * (3.0 - 2.0 * behind))
                a, b, gone = a * keeps, b * keeps, (1.0 - seen)[:, None] * np.ones((n, 1))
                d = np.einsum("nij,nj->ni", H, np.stack([np.sin(a) * np.cos(b), -np.cos(a) * np.cos(b), np.sin(b)], 1))
                r = 1.0 / ((1.0 - gone) / np.maximum(r, .12) + gone / 1.5)
            to, far = to + w * d, far + w / np.maximum(r, .12)
        if ("gaze", ("far",)) in values:  # they look through what is before them
            far = far * (1.0 - .97 * np.clip(values["gaze", ("far",)] * np.ones(n), 0.0, 1.0))[:, None]
        look = lambda k: values.get(("face", ("number", f"look {k}")), 0.0)  # noqa: E731
        yaw, pitch = toward(np.einsum("nji,nj->ni", H, T.unit(to)))
        side, high, low = self.reach
        wander = 1.0 + ROAMS * far[:, 0] * sum((w * values.get(("gaze", ("wide", g)), 0.0) for g, w in goals.items() if g is not None), 0.0 * np.ones(n))  # over a face or a thing as large as it is seen
        yaw, pitch = (v + m * look(k) + values.get(("gaze", ("dart", i)), 0.0) * wander for i, (v, m, k) in enumerate(((yaw, side, "x"), (pitch, high, "y"))))
        shut = np.clip(values.get(("face", ("number", "blink")), 0.0), 0.0, 1.0)  # under a lid that goes down an eye sinks too, so that half a blink shows no white alone
        pitch = pitch * (1 - .75 * shut) - .10 * shut
        yaw, pitch = _within(yaw, 1.08 * side, 1.08 * side), _within(pitch, 1.1 * low, 1.1 * high)
        d = np.stack([np.sin(yaw) * np.cos(pitch), -np.cos(yaw) * np.cos(pitch), np.sin(pitch)], 1)
        d, r = np.einsum("nij,nj->ni", H, d), 1 / far
        for s in ("left", "right"):
            eye = self.eye(S, s)
            self._aim(out, s, eye, mid + d * r + (1 - c.eyes.get("converge", 1.0)) * (eye - mid), H, n)
        up, down = np.clip(pitch / high, 0, 1.2), np.clip(-pitch / low, 0, 1.2)
        aside, other = np.clip(yaw / side, 0, 1.2), np.clip(-yaw / side, 0, 1.2)
        return {"eyeLookOutLeft": aside, "eyeLookInRight": aside, "eyeLookOutRight": other, "eyeLookInLeft": other, "eyeLookUpLeft": up, "eyeLookUpRight": up, "eyeLookDownLeft": down, "eyeLookDownRight": down}

    # -- hands -----------------------------------------------------------------------------
    @functools.lru_cache(None)
    def hand(self, side):
        """A hand by its side, or what closes on a thing at the end of a limb by that one's name; None where the card says nothing of its fingers."""
        if side in self.chains:
            limb = self.chains[side].limb
            return _Hand(self, side, limb) if limb.fingers else None
        return _Hand(self, side) if self.card.fingers else None

    @staticmethod
    def _held(values, hand, n):
        """How a hand is held, the drawings that it is told mixed: numbers for each finger, or none where it is told nothing."""
        out = {}
        for (name, w), v in values.items():
            if name == hand and isinstance(w, tuple) and w[0] in ("drawing", "curl", "joint"):
                more = {w[1]: np.eye(3)[w[2]]} if w[0] == "joint" else HANDS[w[1]] if w[0] == "drawing" else {w[1]: .16 if w[1] == "spread" else HANDS["fist"][w[1]]}
                for k, x in more.items():
                    out[k] = out.get(k, 0.0) + np.asarray(v, float)[..., None] * np.asarray(x if np.ndim(x) else (x,), float)
        return {k: np.broadcast_to(v, (n, v.shape[-1])) for k, v in out.items()}

    def _fingers(self, out, values, n, steps={}, ended={}):
        for hand in self._controls.hands:
            side = hand.split(" ")[0]
            how = self._held(values, hand, n)
            if how and self.hand(side) is not None:
                if ("fist", "") in steps and (hand, ("drawing", "relaxed")) in values:  # who marches or runs has it closed
                    much = (steps["fist", ""] * np.clip(np.asarray(values[hand, ("drawing", "relaxed")], float) * np.ones(n), 0.0, 1.0))[:, None]
                    how = {k: v + much * (np.asarray(HANDS["fist"][k] if np.ndim(HANDS["fist"][k]) else (HANDS["fist"][k],), float) - v) for k, v in how.items()}
                if (hand, ("drawing", "relaxed")) in values and any((hand, ("palm", i)) in values for i in range(3)) and hand in ended:  # shown to somebody
                    shown = sum(np.asarray(values.get((hand, ("palm", i)), 0.0), float) ** 2 for i in range(3)) * (1.0 - np.asarray(values.get((hand, ("fitted",)), 0.0), float))
                    up = np.clip(((ended[hand][1] @ self.hand(side).along)[:, 2] - GOES_UP[0]) / GOES_UP[1], 0.0, 1.0)
                    much = (up * up * (3 - 2 * up) * np.clip(shown * np.asarray(values[hand, ("drawing", "relaxed")], float), 0.0, 1.0) * np.ones(n))[:, None]
                    how = {k: v + much * (np.atleast_1d(np.asarray(RAISED[k], float)) - np.atleast_1d(np.asarray(HANDS["relaxed"][k], float))) for k, v in how.items()}
                lie = 0.0  # on its own body each finger lies on the skin
                on = [(w[1], v) for (name, w), v in values.items() if name == hand and isinstance(w, tuple) and w[0] == "on"]
                for _, much, (_, _, joints) in self._lies_on(values, hand, on, np.maximum(sum((np.asarray(v, float) for _, v in on), 0.0 * np.ones(n)), 1.0), n):
                    if joints is not None:
                        lie = lie + much
                        how = {k: v + much[:, None] * (joints[k] - np.asarray(HANDS["relaxed"][k], float)) if k in joints else v for k, v in how.items()}
                hung = sum((np.asarray(v, float) for g, v in on if g.at == f"{side} side"), 0.0) * np.asarray(values.get((hand, ("drawing", "relaxed")), 0.0), float) * (1.0 - np.asarray(values.get((hand, ("fitted",)), 0.0), float))
                if not isinstance(hung, numpy.ndarray) or hung.any():  # and by its side they hang from the knuckles, half closed, each a little more than the one before
                    hung = (np.clip(hung * np.ones(n), 0.0, 1.0) * (1.0 - steps.get(("fist", ""), 0.0)))[:, None]
                    how = {k: v + hung * np.asarray(HANGING[k], float) if k in HANGING else v for k, v in how.items()}
                if ("gaze", ("finger unrest", side, 0)) in values:  # fingers that hold nothing and say nothing are never quite still
                    loose = sum((np.asarray(values[c], float) for k in ("relaxed", "open", "flat") if (c := (hand, ("drawing", k))) in values), 0.0) * np.ones(n)
                    loose = loose * (1.0 - np.asarray(values.get((hand, ("fitted",)), 0.0), float)) * (1.0 - lie)  # and those that lie on something lie still
                    for i, k in enumerate(_FOUR):
                        if k in how:
                            more = np.asarray(values["gaze", ("finger unrest", side, i)], float) + np.asarray(values.get(("gaze", ("stands", side, "closes")), 0.0), float) * (.8 + .15 * i)
                            how[k] = how[k] + (np.clip(loose, 0.0, 1.0) * more)[:, None] * np.asarray(HANDS["fist"][k])
                shape = self.hand(side)
                told = np.clip(sum((np.asarray(v, float) for c, v in values.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "drawing"), 0.0) * np.ones(n), 0.0, 1.0)
                for bone, R in shape.from_rest(shape.turns(how), told):
                    self._turn(out, bone, R)

    def on_goals(self, keys, start=None, laden=None, there=None):
        """A hand is on one thing at a time: a pose that names one has it on none of the others that the act names, and until it is said where a hand
        is, it is where the figure stands with it. On a place of the figure's own it is held as is usual there, its fingers too, unless the same pose says how; over
        points of the scene it stays as it was told. `start`: what it does before the first of them. `laden`: whether a hand holds something at a second, `there`: where a point of the figure is in the scene (`ways`)."""
        first = self.stands if start is None else start
        hold = dict.fromkeys(c for p in [first, *keys.values()] for c in p if isinstance(c[1], tuple) and c[1][0] in ("fingers", "palm", "with"))
        was = {}  # what each was on in the pose before
        for h in (*self._controls.limbs, "hips", "head"):
            was[h] = next((c for c in first if c[0] == h and isinstance(c[1], tuple) and c[1][0] == "on" and first[c] > .5), None)
            goals = dict.fromkeys(c for p in [first, *keys.values()] for c in p if c[0] == h and isinstance(c[1], tuple) and c[1][0] == "on")
            for t, p in keys.items():
                if (h, ("off",)) in p:  # as it stands when nothing is said of it; but for its fingers, as long as it has something in them
                    usual = {c: v for c, v in self.stands._says.items() if c[0] == h} if h not in ("hips", "head") else {}
                    how = ("fingers", "palm", "with", "bends", *(() if laden is not None and laden(h, t) else ("curl", "drawing", "joint", "fitted", "leans")))
                    how = {c: self._controls.value_at_rest(c) for q in (first, *keys.values()) for c in q if c[0] == h != "head" and (c[1] in ("turn", "nod", "tilt") or isinstance(c[1], tuple) and c[1][0] in how)}
                    usual = {c: v for c, v in usual.items() if c in how or not (isinstance(c[1], tuple) and c[1][0] in ("curl", "drawing", "joint", "leans"))}
                    places = {(h, (k, c[1][1], i)): 0.0 for c in {**goals, **usual} if isinstance(c[1], tuple) and c[1][0] == "on" for k, many in (("by", 3), ("held", 4)) for i in range(many)}
                    places = {c: v for c, v in places.items() if any(c in q for q in (first, *keys.values()))}
                    p = keys[t] = Pose({**{c: 0.0 for c in goals}, **places, **how, **usual, **{c: v for c, v in p._says.items() if c != (h, ("off",))}}, p.of)
                    was[h] = None
                    continue
                mine = [c for c in p if c in goals]
                if mine:
                    p = keys[t] = Pose({**{(h, ("by", c[1][1], i)): 0.0 for c in mine for i in range(3)}, **p._says}, p.of)
                    if any((h, ("held", c[1][1], 0)) in q for c in mine for q in (first, *keys.values())):  # as it goes to a place by itself
                        p = keys[t] = Pose({**{(h, ("held", c[1][1], i)): 0.0 for c in mine for i in range(4)}, **p._says}, p.of)
                    usual = [*(c for c in hold if c[0] == h), *((h, k) for k in ("turn", "nod", "tilt") if h in self._controls.hands and any((h, k) in q for q in (first, *keys.values())))] if any(isinstance(c[1][1].at, str) and p[c] for c in mine) else []
                    if h in self._controls.hands and not usual and any(p[c] for c in mine) and any((h, (k, 0)) in p for k in ("fingers", "palm")):  # how it is held there is said: no turn of before is on top
                        usual = [(h, k) for k in ("turn", "nod", "tilt") if any((h, k) in q for q in (first, *keys.values()))]
                    if h in self._controls.hands and not any(c[0] == h and isinstance(c[1], tuple) and c[1][0] == "with" for c in p) and not (laden is not None and laden(h, t) and laden(h, t - 1e-3)) and self._at_other_work(was.get(h), next((c for c in mine if p[c]), None), there or self._to_scene):
                        usual += [c for c in hold if c[0] == h and c[1][0] == "with" and c not in usual]  # what of it was put there is over with that place
                    shape = {}
                    to = next((c for c in mine if p[c] and isinstance(c[1][1].at, str) and c[1][1].at in self.card.places), None)
                    if h in self._controls.hands and to is not None and was.get(h) != to and not (laden is not None and laden(h, t)):  # and its fingers, as it comes there from elsewhere
                        kinds = {k for k in ("curl", "drawing", "joint") if k != "drawing" or not any(c[0] == h and isinstance(c[1], tuple) and c[1][0] == k for c in p)}  # a finger that is said is added to that
                        shape = {c: self.stands.get(c, self._controls.value_at_rest(c)) for q in (first, *keys.values()) for c in q if c[0] == h and isinstance(c[1], tuple) and c[1][0] in kinds}
                    keys[t] = Pose({**{c: 0.0 for c in [*(g for g in goals if g not in mine), *usual]}, **shape, **p._says}, p.of)
                    was[h] = next((c for c in mine if p[c]), None)

    def _at_other_work(self, was, now, there) -> bool:
        """Whether a hand that was on the one goal is elsewhere on the other: at another thing or place, or at a point that is further off than one works about."""
        if was is None or now is None or was == now:
            return was != now
        a, b = was[1][1].at, now[1][1].at
        if not all(isinstance(p, tuple) for p in (a, b)):
            return not any(isinstance(p, Follows) and isinstance(p.of, tuple) for p in (a, b))  # a point that goes by values may be anywhere
        arm, hand = (numpy.asarray(there(self.rig.bones[self.card.side(self.card.body[n], now[0].split(" ")[0])]["rest"][:3, 3], 0.0), float) for n in ("arm", "hand"))
        return float(numpy.linalg.norm(numpy.subtract(a, b))) > .4 * float(numpy.linalg.norm(hand - arm))

    # -- acting ----------------------------------------------------------------------------
    def feels(self, plain: Mapping, begins: Mapping, start, *, within=None, overlap=None, push: float = 0.0) -> dict:
        """The ways of all that an act says of feelings (`rig.feels`), and of the features that they move; both are taken out of `plain`, what it says at its seconds."""
        c = self._controls
        late = _by_part(OVERLAP, overlap)
        parts = {p: next((late[n] for n in (p, p.split(" ")[-1] + "s") if n in late), 0.0) for p in ("left eye", "right eye", "left brow", "right brow", "mouth")}
        felt = feels.spelled(plain, begins, start, c.face_says, parts, self.seed)
        if felt is None:
            return {}
        usual = {**_by_part(WITHIN, within), breath.BREATH: breath.TURNS}
        keys = {t: Pose(says, c) for t, says in felt.keys.items()}
        return (act(keys, Pose(dict(start), c), overlap=parts, push=push, within=usual, begins=felt.begins) if keys else {}) | felt.ways

    def ways(self, keys, start, *, within=None, overlap=None, push=0.0, begins=None, place=None, there=None, stops=(), off=(), laden=None, gives=None, **_more):
        """Each control's way through poses at their seconds, from `start`; `keys` without their looks. `place`: where a goal is, in the figure's own space, and
        `there` where a point of that is in the scene.
        `stops`: seconds at which a hand doesn't pass, since it takes something or lets go. `off`: boxes of the scene that hands go round (`round_box`).
        `laden`: whether a hand holds something at a second; then it sets out no sooner than is usual, for another may be about to take that from it.
        `gives`: the seconds from which another has what a hand had, by hand; it goes away then and not before, quickly if need be."""
        keys = self._raised_for(keys, start, place or self._place_now, there or self._to_scene, laden)
        keys = self._past_shoulder(keys, start, place or self._place_now, there or self._to_scene)
        keys = self._puts_its_weight(keys, start)
        hits = {(c[0], t): float(v) for t, p in keys.items() for c, v in p.items() if c[1] == ("hits",)}
        if hits:
            keys = {t: Pose({c: v for c, v in p._says.items() if c[1] != ("hits",)}, p.of) for t, p in keys.items()}
        if off:
            keys = self._round(keys, start, begins or {}, place or self._place_now, there or self._to_scene, off)
        self.on_goals(keys, start, laden, there)
        hands = self._controls.hands
        told = within is not None and (not isinstance(within, Mapping) or within.get("hands", WITHIN["hands"]) != WITHIN["hands"] or any(h in within for h in hands))
        said_of_head = within is not None and (not isinstance(within, Mapping) or "head" in within)
        usual = WITHIN if self._controls.has_face else {**WITHIN, **dict.fromkeys(self._controls.words, WITHIN[...])}  # the words of one without a face are of its body
        usual = {**usual, **{w: float(s) for w, s in self.card.data.get("takes", {}).items()}}
        within = {n: v for n, v in _by_part(usual, within).items() if n != "hands" or hands}
        overlap = {n: v for n, v in _by_part(OVERLAP, overlap).items() if n != "hands" or hands}
        ways = act(keys, start, overlap=overlap, push=push, within=within, begins=begins) if any(len(p) for p in keys.values()) else {}
        ways = self._waits(ways, begins or {}, laden, gives)
        place = place or self._place_now
        ways = self._onward(ways if told else self._by_how_far(ways, begins or {}, place, laden, gives), place, stops)
        if not said_of_head:
            ways = self._head_goes(ways, begins or {}, place)
        ways = self._loosens(self._sits_down(ways))
        ways, softly = _struck(_thrown(ways, {(h, t): v for (h, t), v in hits.items() if h in hands}, self._has_joint, self._leg if self.legs else 0.0), hits) if hits else (ways, {})
        return carried(ways, {*self._controls.limbs, *self.chains, "left elbow", "right elbow"}, hands, softly)

    def _raised_for(self, keys, start, place, there, laden=None) -> dict:
        """The poses with one more before each in which a hand hits a place of the scene, where it isn't drawn back for that yet: beside its shoulder, on the other side of it than the blow goes to, and
        as far as the blow is hard; and what a hand holds that hits springs back a little after it. Two hands that meet as they hit, a clap, come from where they are."""
        hits = {(c[0], t): float(v) for t, p in keys.items() for c, v in p.items() if c[1] == ("hits",) and c[0] in self._controls.hands and v > 0}
        if not hits or "arm" not in self.card.body:
            return keys
        def is_at(hand, t):
            """Where a pose of a second has a hand; False where it says nothing of that, None where that is no place of the scene."""
            goal = next((c[1][1] for c, v in (start if t is None else keys[t]).items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None)
            if goal is None:
                return False
            if isinstance(goal.at, str) or (p := place(goal, t or 0.0)) is None:
                return None
            says = start if t is None else keys[t]
            return numpy.asarray(p, float) + [float(says.get((hand, ("by", goal, i)), 0.0)) for i in range(3)]

        out = dict(keys)
        for (hand, t), hard in sorted(hits.items()):
            p, side = is_at(hand, t), hand.split(" ")[0]
            before = [u for u in sorted(keys) if u < t and any(c[0] == hand and (c[1] == ("off",) or isinstance(c[1], tuple) and c[1][0] in ("on", "holds")) for c in keys[u])]
            if p is None or p is False or any(h != hand and u == t for h, u in hits):
                continue
            shoulder, wrist = (self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            long, x = float(numpy.linalg.norm(wrist - shoulder)), 1.0 if side == "left" else -1.0
            way = numpy.array([float(keys[t].get((hand, ("aims", i)), 0.0)) for i in range(3)]) * (1, -1, 1)
            if not way.any():
                way = numpy.array([0.0, 0.0, -1.0] if p[2] < shoulder[2] - .3 * long else [0.0, -1.0, 0.0])
            way, (aside, front, back) = way / numpy.linalg.norm(way), DRAWN_BACK
            to = shoulder + long * (numpy.array([aside * x, -front, 0.0]) - back * way)
            to[0] += .25 * (p[0] - to[0])
            row = [u for h, u in sorted(hits) if h == hand]
            nth = 1.0 + BLOWS_FROM[0] * (_nth_blow(row.index(t), len(row)) - 1.0) if len(row) > 1 else 1.0
            to[0] += (nth != 1.0) * BLOWS_FROM[1][row.index(t) % 3] * long * x
            wide = 1.0 if laden is not None and laden(hand, t) else min(max((hard - KNOCKS[0]) / (KNOCKS[1] - KNOCKS[0]), 0.0), 1.0)
            to = p + wide * min(hard, 1.0) * nth * (to - p) - (1.0 - wide) * KNOCKS[2] * min(hard / KNOCKS[0], 1.0) * long * way
            after = min((u for u in keys if u > t and any(c[0] == hand and (c[1] == ("off",) or isinstance(c[1], tuple) and c[1][0] in ("on", "holds")) for c in keys[u])), default=math.inf)
            if laden is not None and laden(hand, t) and after - t > SPRINGS[1] + .1:
                off = Goal(tuple(float(v) for v in there(p - SPRINGS[0] * long * min(hard, 1.0) * way, t)), hand)
                off.springs = True
                out[t + SPRINGS[1]] = Pose({**(out[t + SPRINGS[1]]._says if t + SPRINGS[1] in out else {}), (hand, ("on", off)): 1.0}, keys[t].of)
            was = is_at(hand, before[-1] if before else None)
            gap = t - (before[-1] if before else 0.0)
            if gap < .16 or was is not None and was is not False and not (hand, before[-1] if before else None) in hits and (was - p) @ -way > IS_BACK * long * max(wide, .5):
                continue
            goal = Goal(tuple(float(v) for v in there(to, t)), hand)
            at = t - min(DRAWN_FOR * nth * (.5 + .5 * min(hard, 1.0)), .42 * gap)
            out[at] = Pose({**(out[at]._says if at in out else {}), (hand, ("on", goal)): 1.0}, keys[t].of)
            since = (before[-1] if before else 0.0) + (SPRINGS[1] if (hand, before[-1] if before else None) in hits else 0.0)
            if hard > OUT_FIRST[0] and at - since > OUT_FIRST[1] and not any(since < u < at for u in out if any(c[0] == hand for c in out[u])):  # out to its side first, and up there: not past the face
                over = p + OUT_FIRST[2] * (to - p)
                over[0] = to[0]
                on = at - OUT_FIRST[3] * (at - since)
                out[on] = Pose({**(out[on]._says if on in out else {}), (hand, ("on", Goal(tuple(float(v) for v in there(over, t)), hand))): 1.0}, keys[t].of)
        return dict(sorted(out.items()))

    def _puts_its_weight(self, keys, start) -> dict:
        """The poses with what the body does for its hands' work, `("works", i)` of each as a pose says it: until that hand goes elsewhere and nothing is said of it. And its feet, `BRACES`, unless they have been put
        somewhere."""
        hands, c = (*self._controls.hands, *self._controls.rests), self.card.body
        some = any(isinstance(w, tuple) and w[0] == "works" for p in keys.values() for h, w in p if h in hands)
        its = {(h, i): start.get(("chest", ("works", h, i)), 0.0) for h in hands for i in range(3)}
        if "chest" not in c or not some and not any(its.values()):
            return keys
        out, braced = {}, start.get(("chest", ("braces",)), 0.0)
        said = lambda p, h, kinds: any(n == h and isinstance(w, tuple) and w[0] in kinds and v for (n, w), v in p.items())  # noqa: E731
        for t in sorted(keys):
            p, more = keys[t], {}
            for h in hands:
                goes = {i: float(p[h, ("works", i)]) for i in range(3) if (h, ("works", i)) in p}
                if not goes and said(p, h, ("on", "off")):
                    goes = dict.fromkeys(range(3), 0.0)
                if any(abs(v - its[h, i]) > 1e-9 for i, v in goes.items()):
                    its |= {(h, i): v for i, v in goes.items()}
                    more |= {("chest", ("works", h, i)): its[h, i] for i in range(3)}
            if any(said(p, h, ("works",)) or more for h in hands):
                ahead = sum(its[h, 1] for h in hands)
                to = 0.0 if abs(ahead) < BRACES or any(name in self._controls.feet and isinstance(w, tuple) and w[0] == "on" and v and not self._stands_on(w[1]) for q in (start, *keys.values()) for (name, w), v in q.items()) else float(numpy.sign(ahead))
                if to != braced:
                    more["chest", ("braces",)] = braced = to
            says = {k: v for k, v in p._says.items() if not (k[0] in hands and isinstance(k[1], tuple) and k[1][0] == "works")}
            out[t] = Pose({**says, **more}, p.of)
        return out

    def _past_face(self, keys, start, place, there) -> dict:
        """The poses with one more between two in which a hand comes from over its head to before its chest or lower, or goes up there, past its face: it goes round that, out to its side."""
        if self._room is None:
            return keys
        last, middle, half = self._room
        head, out = numpy.asarray(self._goes(self._at_rest, last, middle)[0], float), dict(keys)
        for hand in self._controls.hands:
            side = hand.split(" ")[0]
            shoulder, wrist = (self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
            long, x, was, before = float(numpy.linalg.norm(wrist - shoulder)), 1.0 if side == "left" else -1.0, None, 0.0

            def at(p, t):
                goal = next((c[1][1] for c, v in p.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None)  # noqa: B023
                if goal is None or (q := place(goal, t)) is None:
                    return None
                return numpy.asarray(q, float) + [float(p.get((hand, ("by", goal, i)), 0.0)) for i in range(3)]  # noqa: B023

            was = at(start, 0.0)
            for t in sorted(keys):
                if not any(c[0] == hand and (c[1] == ("off",) or isinstance(c[1], tuple) and c[1][0] == "on" and v) for c, v in keys[t].items()):
                    continue
                to = at(keys[t], t)
                if was is not None and to is not None and max(was[2], to[2]) > head[2] + .5 * half[2] and min(was[2], to[2]) < shoulder[2] and t - before > PAST_FACE[0]:
                    much = (head[2] - was[2]) / (to[2] - was[2])
                    by = (was + much * (to - was) - head) * (1, 1, 0)
                    if float(numpy.linalg.norm(by)) < half[0] + PAST_FACE[1] * long:
                        beside = Goal(tuple(float(v) for v in there(shoulder + long * numpy.array(PAST_FACE[2]) * (x, 1, 1), t)), hand)
                        u = before + (t - before) * (.5 if to[2] < was[2] else .4)
                        out[u] = Pose({**(out[u]._says if u in out else {}), (hand, ("on", beside)): 1.0}, keys[t].of)
                was, before = to, t
        return dict(sorted(out.items()))

    def _past_shoulder(self, keys, start, place, there) -> dict:
        """The poses with one more before each in which a hand comes to the back of the head or the neck, or goes from there: it goes past the shoulder, out to its side and in front of it, and not up behind the back."""
        if "arm" not in self.card.body:
            return keys
        keys = self._past_face(keys, start, place, there)
        behind = {n for n, (bone, *p) in self.card.places.items() if self._turns_with_head(bone) and p[1] > AT_NAPE[0]}
        if not behind:
            return keys
        out = dict(keys)
        for hand in self._controls.hands:
            says = lambda p: next((c[1][1] for c, v in p.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None)  # noqa: B023, E731
            at, was, last = 0.0, (g := says(start)) is not None and g.at in behind, 0.0
            for t in sorted(keys):
                goal = says(keys[t])
                off = goal is None and any(c == (hand, ("off",)) for c in keys[t])
                if goal is None and not off:
                    continue
                now_ = goal is not None and isinstance(goal.at, str) and goal.at in behind
                if now_ != was and (gap := t - last) > 2 * AT_NAPE[1]:
                    side = hand.split(" ")[0]
                    shoulder, wrist = (self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("arm", "hand"))
                    long, x = float(numpy.linalg.norm(wrist - shoulder)), 1.0 if side == "left" else -1.0
                    at = t - min(AT_NAPE[1], .4 * gap)
                    over = Goal(tuple(float(v) for v in there(shoulder + long * numpy.array(PAST_IT) * (x, 1, 1), at)), hand)
                    out[at] = Pose({**(out[at]._says if at in out else {}), (hand, ("on", over)): 1.0}, keys[t].of)
                was, last = now_, t
        return dict(sorted(out.items()))

    def _turns_with_head(self, bone: str) -> bool:
        """Whether a bone is one that turns with the head."""
        return bone in {b for b, *_ in self.card.body.get("head", ())}

    def _has_joint(self, name: str) -> bool:
        """Whether a pose may turn a part of the body by this name."""
        side, _, part = name.rpartition(" ")
        return (part or name) in self.card.body and not (name == "chest" and self.chains and "arm" not in self.card.body)

    def _waits(self, ways, begins, laden, gives):
        """Limbs that aren't hands stay with what they have out for another until that one has it (`_by_how_far` sees to hands), unless a pose says when they set out."""
        out, said = dict(ways), [t[0] if isinstance(t, tuple) else t for t in begins]
        for limb, us in (gives or {}).items():
            for c, w in ways.items() if us and limb not in self._controls.hands else ():
                if c[0] != limb or type(w) is not Way:
                    continue
                x, y, m = (list(v) for v in (w.times, w.values, w.slopes))
                for i in reversed(range(len(x) - 1)):
                    a, b = float(x[i]), float(x[i + 1])
                    if y[i] != y[i + 1] and (waits := [u for u in (min(u, b - .25) for u in us if a < u < b) if u > a]) and laden(limb, a) and not any(abs(b - t) < .11 for t in said):
                        x.insert(i + 1, max(waits)), y.insert(i + 1, y[i]), m.insert(i + 1, 0.0)
                        m[i] = 0.0
                if len(x) != len(w.times):
                    out[c] = Way(numpy.array(x), numpy.array(y), numpy.array(m), w.first)
        return out

    def _round(self, keys, start, begins, place, there, off):
        """The poses with places between them where a hand would go through one of the boxes that it keeps `off`: over an edge, the shortest way round."""
        out, on = dict(keys), lambda says, hand: next((c[1][1] for c, v in says.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and v > .5), None)  # noqa: E731
        for hand in self._controls.hands:
            side = hand.split(" ")[0]
            if "arm" not in self.card.body:
                continue
            hangs, arm = (self.rig.bones[self.card.side(self.card.body[k], side)]["rest"][:3, 3] for k in ("hand", "arm"))
            long = float(numpy.linalg.norm(hangs - arm))
            goal, by = on(start, hand), numpy.zeros(3)
            p, was = hangs if goal is None else place(goal, 0.0), 0.0
            for t in sorted(keys):
                says = keys[t]
                to, moves = on(says, hand), any((hand, ("by", goal, i)) in says for i in range(3))
                if to is None and not moves:
                    if goal is not None and says.get((hand, ("on", goal)), 1.0) < .5:
                        goal, p, was = None, hangs, t
                    continue
                goal = to or goal
                by = numpy.array([float(says.get((hand, ("by", goal, i)), 0.0)) for i in range(3)])
                q = place(goal, t)
                if q is None:
                    p, was = None, t
                    continue
                q = q + by
                if p is not None and t - was > .2:
                    for box in off:
                        if len(over := round_box(there(p, was), there(q, t), *box)):
                            way = numpy.array([there(p, was), *over, there(q, t)])
                            far = numpy.concatenate([[0.0], numpy.cumsum(numpy.linalg.norm(numpy.diff(way, axis=0), axis=1))])
                            takes = min(t - begins[t] if t in begins else .32 + .38 * min(far[-1] / long, 2.0), t - was)
                            for x, f in zip(over, far[1:-1] / far[-1]):
                                at = t - takes * (1.0 - min(max(f, .3), .75))
                                on_way = Goal(tuple(float(v) for v in x), hand)
                                on_way.passes = True
                                out[at] = Pose({**(out[at]._says if at in out else {}), (hand, ("on", on_way)): 1.0}, says.of)
                            break
                p, was = q, t
        return dict(sorted(out.items()))

    @functools.cached_property
    def _at_rest(self):
        return self.rig({}, 1)

    def _place_now(self, goal, _second=None):
        """Where a goal is as one says so, in the figure's own space, or None."""
        if isinstance(goal.at, str):
            return self.own_places[goal.at](self._at_rest)[0]
        p = goal.at(0.0) if callable(goal.at) else goal.at
        return (numpy.asarray([float(v) for v in p]) - self._to_own[1]) @ self._to_own[0].T

    def _onward(self, ways, place, stops):
        """The ways of an act in which a hand that is to be somewhere else by the time that it takes goes on through a place without stopping there, as far as
        the next one lies the same way. So a pose between two others makes an arc of what they do."""
        out = dict(ways)
        for hand in self._controls.hands:
            on = {c: w for c, w in ways.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and type(w) is Way}
            goes = sorted({(float(w.times[i]), float(w.times[i + 1])) for w in on.values() for i in range(len(w.times) - 1) if w.values[i] != w.values[i + 1]})
            at = lambda t: next((c for c, w in on.items() if w(t) > .999), None)  # noqa: B023, E731
            for (a, b), (b_, c) in zip(goes, goes[1:]):
                three = [at(t) for t in (a, b, c)]
                if b_ - b > 1e-6 or None in three or any(abs(b - t) < .11 for t in stops) or not isinstance(three[1][1][1].at, tuple):
                    continue
                p = [place(k[1][1], t) for k, t in zip(three, (a, b, c))]
                if any(v is None for v in p):
                    continue
                by = [numpy.array([float(ways[k](t)) if (k := (hand, ("by", g[1][1], i))) in ways else 0.0 for i in range(3)]) for g, t in zip(three, (a, b, c))]
                d, e = p[1] + by[1] - p[0] - by[0], p[2] + by[2] - p[1] - by[1]
                far = float(numpy.linalg.norm(d) * numpy.linalg.norm(e))
                on_ = max(float(d @ e) / far, 0.0) if far > 1e-9 else 0.0
                round_ = [T.unit(v + w - self.rig.bones[self.card.side(self.card.body["arm"], hand.split(" ")[0])]["rest"][:3, 3]) for v, w in zip(p, by)]
                if three[1][1][1].passes:
                    on_ = max(on_, .75)  # it is there for the way's sake alone
                else:
                    on_ *= min(max((min(float(round_[0] @ round_[1]), float(round_[1] @ round_[2])) - .2) / .5, 0.0), 1.0)  # and not as it swings far round its shoulder
                for k, sign in ((three[0], -1.0), (three[2], 1.0)):
                    if on_ and three[0] != three[2]:
                        w = out[k]
                        slopes = w.slopes.copy()
                        slopes[int(numpy.argmin(abs(w.times - b)))] = sign * on_ / (c - a)
                        out[k] = Way(w.times, w.values, slopes, w.first)
        return out

    def _loosens(self, ways):
        """The ways of an act in which an arm that goes down to hang is let go from its end: the fingers and the wrist are loose before it has come far; and one that is raised from there into the air has
        them come last. A hand that takes something, or has it, is as that asks."""
        out = dict(ways)
        for hand in self._controls.hands:
            hangs = next((c for c in ways if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and c[1][1].at == f"{hand.split(' ')[0]} side" and type(ways[c]) is Way), None)
            if hangs is None or any(c[0] == hand and isinstance(c[1], tuple) and c[1][0] in ("held", "fitted", "tip") for c in ways):
                continue
            goals = [(c[1][1], w) for c, w in ways.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and type(w) is Way]
            spans = []
            for a, b, to, _ in ways[hangs].parts():
                free = all(g.point for g, w in goals if (hand, ("on", g)) != hangs and max(w(a), w(b)) > .5)
                if b - a > .25 and free and to in (0.0, 1.0):
                    spans.append((a, b, *((a, a + LOOSE * (b - a)) if to else (a + (1 - LOOSE) * .6 * (b - a), b))))
            for c, w in ways.items() if spans else ():
                if c[0] != hand or type(w) is not Way or not (c[1] in ("turn", "nod", "tilt") or isinstance(c[1], tuple) and c[1][0] in ("fingers", "palm", "drawing", "curl")):
                    continue
                x, y = [float(w.times[0])], [float(w.values[0])]
                for i in range(1, len(w.times)):
                    a, b = float(w.times[i - 1]), float(w.times[i])
                    span = next((s for s in spans if abs(s[0] - a) < .2 and abs(s[1] - b) < .2), None) if w.values[i] != w.values[i - 1] else None
                    if span and max(span[2], x[-1]) + .05 < min(span[3], b):
                        x += [max(span[2], x[-1] + 1e-6), min(span[3], b - 1e-6)]
                        y += [float(w.values[i - 1]), float(w.values[i])]
                    x.append(max(b, x[-1] + 1e-6)), y.append(float(w.values[i]))
                if len(x) > len(w.times):
                    x, y = np.array(x), np.array(y)
                    out[c] = Way(x, y, _slopes(x, y), w.first)
        return out

    def _sits_down(self, ways):
        """The ways of an act in which it sits down or stands up, as a body with weight does that: it bows first, comes down onto its seat without slowing, sinks a
        little as that stops it, and rises again after that; and to stand up it bows before its seat is free."""
        on = {c: w for c, w in ways.items() if c[0] == "hips" and isinstance(c[1], tuple) and c[1][0] == "on" and type(w) is Way}
        if not on or not {"foot", "chest"} <= set(self.card.body):
            return ways
        total = lambda t: sum(float(w(t)) for w in on.values())  # noqa: E731
        moves = sorted({(float(a), float(b)) for w in on.values() for a, b, *_ in w.parts() if b - a > .2})
        out, bows, sinks, readies, drawn = dict(ways), {0.0: 0.0}, {0.0: 0.0}, {0.0: 0.0}, {0.0: 0.0}
        for i, (a, b) in enumerate(moves):
            down = total(b) - total(a)
            if abs(down) < .98:
                continue
            long, until = b - a, min(b + COMES_UP, moves[i + 1][0] if i + 1 < len(moves) else math.inf)
            for c, w in on.items():
                k = int(numpy.argmin(abs(w.times - a)))
                if k + 1 == len(w.times) or w.values[k] == w.values[k + 1]:
                    continue
                x, y, m = out[c].times, out[c].values, out[c].slopes.copy()
                j = int(numpy.argmin(abs(x - b)))
                if down > 0:
                    m[j] = 1.1 / long
                else:
                    x, y, m = numpy.insert(x, j, a + BOWS_FIRST * long), numpy.insert(y, j, y[j - 1]), numpy.insert(m, j, 0.0)
                out[c] = Way(x, y, m, w.first)
            if down > 0:
                bows |= {a: 0.0, a + .5 * long: 1.0, b: 1.0, max(until, b + .05): 0.0}
                sinks |= {b: 0.0, b + min(.1, .4 * (until - b) + .01): 1.0, max(until, b + .05): 0.0}
            else:
                bows |= {a: 0.0, a + .36 * long: 1.0, a + .52 * long: 1.0, b: 0.0}
                since = max(a - READIES[0], moves[i - 1][1] if i else 0.0)
                there = max(a - READIES[1], since + .22)
                readies |= {since: 0.0, there: 1.0, there + .45 * long: 0.0}
                drawn |= {max(there - .30, since): 0.0, there: 1.0, b + HOME[0]: 1.0, b + HOME[1]: 0.0}
        for name, keys in ("bows", bows), ("sinks", sinks), *(() if len(drawn) < 2 else (("readies", readies), ("drawn", drawn))):
            x = sorted(keys)
            out["hips", (name,)] = Way(numpy.array(x), numpy.array([keys[t] for t in x]), numpy.zeros(len(x)), None)
        return out

    def _by_how_far(self, ways, begins, place, laden=None, gives=None):
        """The ways of an act in which a hand sets out the sooner the further it goes: a hand's breadth takes a third of a second, from over the head to the
        side one. What the hand does besides goes with it. One with a thing in it sets out no sooner than it is told, but for what the whole body has to go."""
        out, heads = dict(ways), {b for b, _ in self.card.body.get("head", ())}
        for hand in self._controls.hands:
            side, on = hand.split(" ")[0], {c[1][1]: w for c, w in ways.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] == "on" and type(w) is Way}
            if not on or "arm" not in self.card.body:
                continue
            top = numpy.asarray(self.rig.bones[self.card.side(self.card.body["arm"], side)]["rest"], float)[:3, 3]
            long = float(numpy.linalg.norm(numpy.asarray(self.rig.bones[self.card.side(self.card.body["hand"], side)]["rest"], float)[:3, 3] - top))

            def at(t):
                """Where it is put at a second."""
                g = next((g for g, w in on.items() if w(t) > .999), None)
                p = None if g is None else place(g, t)
                return None if p is None else p + numpy.array([float(w(t)) if (w := ways.get((hand, ("by", g, i)))) is not None else 0.0 for i in range(3)])

            sooner, them = {}, dict.fromkeys((float(a), float(b)) for c, w in ways.items() if c[0] == hand and isinstance(c[1], tuple) and c[1][0] in ("on", "by") and type(w) is Way for a, b, *_ in w.parts())
            for a, b in them:
                if b - a > .1 and not any(-1e-6 < b - (t[0] if isinstance(t, tuple) else t) < .11 for t in begins) and (p := at(a)) is not None and (q := at(b)) is not None:
                    face = TO_FACE * any(isinstance(g.at, str) and w(b) > .999 and self.card.places.get(g.at, ("",))[0] in heads for g, w in on.items())
                    body = max(0.0, *(float(numpy.linalg.norm(v - top)) / long - 1.3 for v in (p, q)))  # all of it goes down to the ground and up again
                    since = max(b - (.32 + .38 * min(float(numpy.linalg.norm(q - p)) / long, 2.0) + .34 * min(body, 2.0) + face), *(y for _, y in them if y <= a + 1e-9), 0.0)  # not before it is where it was going
                    since = max([since, a - .34 * min(body, 2.0), *(min(u, b - .25) for u in (gives or {}).get(hand, ()) if a - .5 < u < b)]) if laden is not None and laden(hand, a) else since
                    if any(getattr(g, "springs", False) and w(a) > .999 for g, w in on.items()):  # from one blow to the next it goes on up from where it sprang back to
                        since = min(since, max(a, b - GOES_UP_FOR))
                    if abs(since - a) > 1e-9 and not any(abs(y - a) < 1e-9 for _, y in them):
                        sooner[a, b] = since
            for c, w in ways.items() if sooner else ():
                if c[0] not in (hand, f"{side} elbow") or type(w) is not Way:
                    continue
                x = w.times.copy()
                for i in range(1, len(x) - 1):
                    if (a := sooner.get((float(x[i]), float(x[i + 1])))) is not None and w.values[i] == w.values[i - 1]:
                        x[i] = max(a, x[i - 1] + 1e-6)
                if (x != w.times).any():
                    first = w.first and next((tuple(x[i:i + 2]) for i in range(len(x) - 1) if tuple(w.times[i:i + 2]) == tuple(w.first)), w.first)
                    out[c] = Way(x, w.values, w.slopes, first)
        return out

    def _head_goes(self, ways, begins, place):
        """The ways of an act in which a head that is put on something sets out the sooner the further it is, since neck and trunk go with it."""
        on, out = {c: w for c, w in ways.items() if c[0] == "head" and isinstance(c[1], tuple) and c[1][0] == "on" and type(w) is Way}, dict(ways)
        if not on:
            return ways

        def at(c, t):
            p = place(c[1][1], t)
            return None if p is None else p + numpy.array([float(w(t)) if (w := ways.get(("head", ("by", c[1][1], i)))) is not None else 0.0 for i in range(3)])

        them = sorted({(float(a), float(b)) for w in on.values() for a, b, *_ in w.parts()})
        for a, b in them:
            if b - a < .1 or any(-1e-6 < b - (t[0] if isinstance(t, tuple) else t) < .11 for t in begins):
                continue
            p, q = (next((at(c, t) for c, w in on.items() if w(t) > .999), self.own_places[next(iter(on))[1][2]](self._at_rest)[0]) for t in (a, b))
            if p is None or q is None:
                continue
            since = max(b - (.40 + .85 * min(float(numpy.linalg.norm(q - p)) / self._leg, 1.0)), *(y for _, y in them if y <= a + 1e-9), 0.0)
            for c, w in on.items() if since < a else ():
                i = int(numpy.argmin(abs(w.times - a)))
                if i + 1 < len(w.times) and i and w.values[i] != w.values[i + 1] and w.values[i] == w.values[i - 1] and abs(w.times[i] - a) < 1e-9:
                    x = out[c].times.copy()
                    x[i] = max(since, x[i - 1] + 1e-6)
                    out[c] = Way(x, w.values, w.slopes, w.first and (float(x[i]), w.first[1]) if w.first and w.first[0] == a else w.first)
        return out

    def act(self, poses, **how) -> "Acting":
        return Acting(self, poses, **how)

    def state(self, pose=None, t=0.0):
        """The rig in a pose alone, for a question or a picture."""
        return Acting(self, {0: pose or {}}, alive=0).state(np.atleast_1d(t))

    def words(self) -> str:
        """What poses may say of it, in one text to read: its expressions, the shapes of each feature that it can show, its hands and feet and the
        places of its own that they go to."""
        c, says = self._controls, {}
        says["face"] = c.whole["face"]
        for part in ("eyes", "brows", "mouth"):
            says[part] = [n for n in c.shapes[part] if n == "rest" or not c.lacks(part, n)]
        says["one side"] = [f"{s} {n}" for n in ("eye", "brow") for s in ("left", "right")]
        if not c.has_face and all(says[p] == ["rest"] for p in ("eyes", "brows", "mouth")):
            says = {}  # one without a face
        says["its own words"] = sorted(w for w in c.words if not c.lacks(w))
        says["single controls of the face"] = [n for n in (*SIDED, *WHOLE) if not c.lacks(n)]
        says["body"] = [n for n in BODY if n in self.card.body] + ["left shoulder", "right shoulder"] * ("shoulder" in self.card.body)
        says["hands and feet"] = [*c.hands, *c.feet]
        says["its own limbs"] = c.limbs[len(c.hands) + len(c.feet):]
        says["how a hand is held"] = HANDS if c.hands and c.fingers else ()
        says["a finger alone"] = [k for k in CURLS if c.hands and c.has_finger(k)]
        says["places"] = self.own_places
        says["what hangs (`loose=`)"] = self.card.hangs
        low, high = self.size
        return "\n".join([f"{self.name}, {high[2] - low[2]:.2f} m tall as it stands", *(f"{n}: {', '.join(v)}" for n, v in says.items() if v)])

    @functools.cached_property
    def points(self):
        """The points of what is seen of it, at rest; of one that has no mesh, of lamps or of words alone, where its bones begin."""
        meshes = [m.points for n, m in self.file.skins.meshes.items() if n not in self.card.hidden]
        return numpy.concatenate(meshes or [numpy.array([b["rest"][:3, 3] for b in self.rig.bones.values() if b["deform"]] or [(0.0, 0.0, 0.0)])])

    # -- pictures --------------------------------------------------------------------------
    @functools.cached_property
    def size(self):
        """The corners of the space it fills as it stands, of what is drawn."""
        P = self._skin_at_rest(self.state, "stands")
        P = P if len(P) else self.points
        return P.min(0), P.max(0)

    def _skin_at_rest(self, state, which: str):
        """The points of its skins in a state that comes of its file alone, kept between runs."""
        from .stage import _kept

        def make():
            S = state()
            P = [self.file.skins.points(n, S, "skin")[0] for n in self.file.skins.meshes if n not in self.card.hidden]
            return numpy.concatenate(P) if P else numpy.zeros((0, 3))

        return _kept("rest", (self.file.key, which, sorted(self.card.hidden)), make, ("skins", "figure", "bones", "limbs", "card", "files", "turns"))

    def view(self, S, of="face", wide=None, aside=.22, up=.02, turns=False):
        """Eyes for a picture of each moment. `of`: the "face"; the "body", from one place that sees all of it; or a hand, a foot or a place of the figure's
        own ("mouth"), which it then goes with. `wide`: metres across the picture there; `aside`: how far round to the figure's left it stands, in
        radians. Before a face it goes where the head goes, and turns with it only where that is asked (`turns`)."""
        way = np.array([math.sin(aside), -math.cos(aside), up])
        if of == "body":
            low, high = self.size
            size, mid = high - low, np.asarray((low + high) / 2, float)
            wide = 1.12 * max(size[2], .7 * abs(math.cos(aside)) * size[0], (.7 * abs(math.cos(aside)) + abs(math.sin(aside))) * size[1] * (size[1] > size[2])) if wide is None else wide
            if "hips" in self.card.body:  # it goes where the figure goes
                mid = mid + (S.matrix(self.card.body["hips"])[:, :3, 3].mean(0) - self.rig.bones[self.card.body["hips"]]["rest"][:3, 3]) * np.array([1.0, 1.0, 0.0])
            return [draft.Eye(mid + 4 * wide * way, mid, wide)] * S.n
        if of != "face":
            limb = of.split(" ")[-1] in ("hand", "foot") and of.split(" ")[-1] in self.card.body
            if of in self.chains:
                at = self._goes(S, self.card.limbs[of].bones[-1], self.chains[of].end)
            elif limb or of in self.card.shares:
                at = S.matrix(self.card.side(self.card.body[of.split(" ")[-1]], of.split(" ")[0]) if limb else self.card.shares[of][-1][0])[:, :3, 3]
            elif of in self.own_places:
                at = self.own_places[of](S)
            else:
                raise KeyError(f"{of!r} is nothing of {self.name!r} to look at: {', '.join(map(repr, ('face', 'body', *self.card.shares, *self.chains, *self.own_places)))}")
            wide = .28 if wide is None else wide
            return [draft.Eye(p + 4.6 * wide * way, p, wide) for p in at]
        if "head" not in self.card.body:
            raise ValueError(f"{self.name} has no head that its card names, so there is no face to look at: say of=\"body\", a place or a limb of its own")
        wide = (.36 if self.card.face else .5 * float(max(self.size[1] - self.size[0]))) if wide is None else wide
        b = self.card.body["head"][-1][0]
        M = S.matrix(b) @ self.rig.bones[b]["back"]
        e = self.card.eyes
        mid = np.array(self.card.data["face_middle"] if "face_middle" in self.card.data else (np.array(e["left"][1:]) + e["right"][1:]) / 2 if "left" in e else self.rig.bones[b]["rest"][:3, 3], float)
        far = 4.6 * wide
        at = mid + far * way
        go = lambda p: M[:, :3, :3] @ p + M[:, :3, 3]  # noqa: E731
        if turns:
            return [draft.Eye(a, b_, wide, up=M[i, :3, :3] @ np.array([0, 0, 1.])) for i, (a, b_) in enumerate(zip(go(at), go(mid)))]
        # The way it looks is that of the head at its middle turn, held; so what turns is seen to turn.
        ahead = T.unit(np.median(np.einsum("nij,j->ni", M[:, :3, :3], np.array([0, -1., 0])), 0))
        yaw, pitch = toward(ahead)
        from_ = turned(yaw * .6 - aside + .22, pitch * .8, 0)[0] @ way
        return [draft.Eye(m + far * from_, m, wide) for m in go(mid)]

    def sheet(self, says=None, path=None, columns=8, size=240, of="face", wide=None, aside=.22):
        """A page of the face in each of the words it knows, or in those of `says`, `{"her words": pose}`; `of`, `wide` and `aside` as in `view`."""
        c = self._controls
        if says is None:
            says = {n: {n: 1} for n in c.whole["face"]} | {f"{p}: {s}": {p: s} for p in ("eyes", "brows", "mouth") for s in list(c.shapes[p])[1:] if not c.lacks(p, s)} | {w: {w: 1} for w in c.words if not c.lacks(w)}
        S = self.posed(says)
        page = sheet.page(sheet.shots(self.file, S, self.view(S, of, wide, aside, turns=True), size, size, hidden=self.card.hidden), list(says), columns)
        if path:
            draft.write_png(path, page)
        return page

    def posed(self, says: Mapping):
        """The rig in each of these poses, `{"her words": pose}`, a row for each: each as the whole of what is said of it, and who looks at nothing looks ahead."""
        c = self._controls
        poses = {n: Pose(feels.stood(v if isinstance(v, Pose) else self.pose(v), c.face_says), c) for n, v in says.items()}
        looks = {n: p.get(("gaze", "at")) for n, p in poses.items()}
        poses = {n: Pose({k: v for k, v in p.items() if k[0] != "gaze"} | ({("gaze", ("eyes", g[0])): 1.0} | {("gaze", (part, g[0], share)): 1.0 for part, share in (("head", g[1]), ("body", g[3])) if share is not None} if (g := looks[n]) is not None and g[0] is not None else {}), c) for n, p in poses.items()}
        self.on_goals(poses)
        poses = list(poses.values())
        keys = dict.fromkeys(k for p in poses for k in p)
        values = {k: np.array([p.get(k, self.stands.get(k, 0.0 if k[0] == "gaze" else c.value_at_rest(k))) for p in poses]) for k in keys}
        for which, ahead in (("eyes", ("eyes", None)), ("head", ("head", None, 0.0)), ("body", ("body", None, 0.0))):  # who looks at nothing looks ahead
            shares = [v for k, v in values.items() if k[0] == "gaze" and k[1][0] == which]
            if shares or which == "body" and any(k[0] == "gaze" and k[1][0] == "head" for k in values):
                values["gaze", ahead] = 1.0 - sum(shares)
        return self.rig(self.said(values, len(poses)), len(poses))


def _by_part(usual, told):
    """How long or how late by part, `told` as one number for all or by part over the `usual`."""
    return {**usual, **({} if told is None else told if isinstance(told, Mapping) else dict.fromkeys(usual, told))}


def _frame(f, p):
    """Rotations whose first axis is along f, the third as near p as it can be."""
    x = T.unit(np.asarray(f, float))
    z = p - x * (p * x).sum(-1, keepdims=True)
    z = T.unit(z)
    return np.stack([x, np.cross(z, x), z], -1)


class _Hand:
    """What a hand's bones say of it at rest: which way the fingers go, where the palm looks, and about what each joint curls."""

    def __init__(self, figure, side, limb=None):
        c, B = figure.card, figure.rig.bones
        self.side = side
        self.bones = {f: [c.side(b, side) for b in bs] for f, bs in c.fingers.items()} if limb is None else {f: list(bs) for f, bs in limb.fingers.items()}
        at = lambda b: B[b]["rest"][:3, 3]  # noqa: E731
        self.bone, self._rests = c.side(c.body["hand"], side) if limb is None else limb.bones[-1], B
        self.wrist = wrist = at(self.bone)
        first = {f: at(bs[0]) for f, bs in self.bones.items()}
        row = [f for f in _FOUR if f in first] + sorted(set(first) - {"thumb", *_FOUR}) or list(first)  # the fingers side by side, from the one next to the thumb
        self.knuckles = (first[row[0]] + first[row[-1]]) / 2
        self.along = along = T.unit(self.knuckles - wrist)
        self.x = x = (1 if side == "left" else -1) if limb is None else (1 if wrist[0] >= 0 else -1)
        self.joints = {f: [at(b) for b in bs] for f, bs in self.bones.items()}
        ends = c.data.get("fingertips") if limb is None else None  # bones past the last joints; without them the last joint is as long as the one before
        self.joints = {f: [*p, at(c.side(ends[f], side)) if ends else p[-1] + .8 * (p[-1] - (p[-2] if len(p) > 1 else wrist))] for f, p in self.joints.items()}
        self.ways = {f: [T.unit(b - a) for a, b in zip(p, p[1:])] for f, p in self.joints.items()}
        self.reach = .5 if limb is None else 1.0
        P = figure._skin_at_rest(lambda: figure.rig({}, 1), "rest")
        self.skin = P[numpy.linalg.norm(P - self.knuckles, axis=1) < 3 * numpy.linalg.norm(self.knuckles - self.wrist)]
        self.wraps = len(first) == 1  # one that goes round a thing to any side
        self.swings = len(row) > 1 and len(self.bones.get("thumb", ())) > 1  # its thumb goes over the palm before it closes
        if len(row) > 1:
            palm = T.unit(np.cross(along, T.unit(first[row[0]] - first[row[-1]]))) * x  # of a left hand that points left with its thumb forward: down
            if limb is not None and not {row[0], row[-1]} <= set(_FOUR):  # what isn't built as a hand: to where its fingers are bent, or its thumb is
                bent = sum(p[-1] - (first[f] + (p[-1] - first[f]) @ along * along) for f, p in self.joints.items() if f != "thumb") + (first["thumb"] - self.knuckles if "thumb" in first else 0.0)
                palm = palm * (-1 if bent @ palm < -1e-6 * numpy.linalg.norm(self.knuckles - wrist) else 1)
        else:  # to the thumb of a claw; else to where it is bent
            palm = first["thumb"] - first[row[0]] if len(first) > 1 else self.joints[row[0]][-1] - wrist
            palm = palm - (palm @ along) * along
            if numpy.linalg.norm(palm) < 1e-3 * numpy.linalg.norm(self.knuckles - wrist):
                palm = numpy.cross(along, (1.0, 0, 0) if abs(along[0]) < .7 else (0, 1.0, 0))
        self._to(T.unit(palm))
        self.flesh, self.straightened = self._flesh(figure), {}
        self.ends = {f: end for f, (end, _) in self.flesh.items()}
        if limb is None and self.swings and set(self.bones) <= {"thumb", *_FOUR}:
            self._straight()

    def _straight(self):
        """Hands are made with their fingers more or less bent and apart, each figure's otherwise. So that a word means the same of all of them, what is said of fingers is said of a hand
        whose fingers go straight on from it, side by side, and whose thumb lies beside them: all that is known of the joints from here on is of that one."""
        for f, ways in self.ways.items():
            to = [self.along] * len(ways) if f != "thumb" else [self.frame @ (numpy.cos(up) * numpy.cos(by), self.x * numpy.cos(up) * numpy.sin(by), numpy.sin(up)) for by, up in (THUMB[:1] * len(ways) + THUMB)[-len(ways):]]
            by = [numpy.asarray(_turn_to(numpy.asarray(a, float)[None], numpy.asarray(b, float))[0], float) for a, b in zip(ways, to)]
            self.straightened[f] = by
            old, new = [*self.joints[f][:-1], self.flesh[f][0]], [self.joints[f][0]]
            for v, a, b, e in zip(by, old, old[1:], self.joints[f][1:]):
                R, last = numpy.asarray(_rolled(v[None])[0], float), new[-1]
                new.append(last + R @ (e - a))
                end = last + R @ (b - a)
            self.joints[f], self.flesh[f], self.ways[f] = new, (end, self.flesh[f][1]), [numpy.asarray(b, float) for b in to]
        self._to(self.palm)

    def from_rest(self, turns, told):
        """What `turns` says of the bones of the hand as it was made, as far as a drawing is `told`."""
        turns = dict(turns)
        for f, bones in self.bones.items():
            before = None
            for k, bone in enumerate(b for b in bones if b in turns):
                R = turns[bone]
                if f in self.straightened:
                    now = _rolled(told[:, None] * self.straightened[f][k])
                    R = R @ now if before is None else np.swapaxes(before, 1, 2) @ R @ now
                    before = now
                yield bone, R

    def _to(self, palm):
        """Its palm looks that way: what follows from that."""
        along, x = self.along, self.x
        self.palm, self.across = palm, T.unit(np.cross(palm, along)) * x
        self.frame = _frame(along, palm)
        # About what each joint curls. The thumb swings round the hand's length over the palm, then its other joints curl toward the fingers' tips.
        self.axes = {f: [T.unit(np.cross(d, self.palm)) for d in ways] for f, ways in self.ways.items() if f != "thumb"}
        if "thumb" in self.ways:
            over = T.unit(palm * .5 - self.across) if self.swings else T.unit((self.knuckles - self.joints["thumb"][0]) + 1e-3 * palm)  # a claw's comes from the other side
            curls = [T.unit(np.cross(d, over)) for d in self.ways["thumb"]]
            self.axes["thumb"] = [along * x, *curls[1:]] if self.swings else curls
        self.inside = self._inside(self.skin)

    def bones_at(self, S) -> list:
        """Of a rig that stands so, for one moment: from the wrist along each finger to its end, and how thick that is."""
        out = []
        for f, bs in self.bones.items():
            end, thick = self.ends[f], self.flesh[f][1]
            last = S.matrix(bs[-1])[0] @ numpy.linalg.solve(numpy.asarray(self._rests[bs[-1]]["rest"], float), numpy.r_[numpy.asarray(end, float), 1.0])
            out.append((np.array([S.matrix(self.bone)[0, :3, 3], *(S.matrix(b)[0, :3, 3] for b in bs), last[:3]]), float(thick)))
        return out

    def beside(self, angle: float) -> "_Hand":
        """One that goes round a thing to another side."""
        out = copy.copy(self)
        out._to(T.unit(numpy.cos(angle) * self.palm + numpy.sin(angle) * numpy.cross(self.along, self.palm)))
        return out

    def _flesh(self, figure) -> dict:
        """Each finger's end as a ball: its middle at rest and how thick it is there, of the skin round its last joint."""
        P, out = self.skin, {}
        mids = {f: (p[-2] + p[-1]) / 2 for f, p in self.joints.items()}
        for f, p in self.joints.items():
            way, long = self.ways[f][-1], float(numpy.linalg.norm(p[-1] - p[-2]))
            far = min([float(numpy.linalg.norm(m - mids[f])) for g, m in mids.items() if g != f] or [long])
            s = (P - p[-2]) @ way
            r = numpy.linalg.norm(P - p[-2] - s[:, None] * way, axis=1)
            near = (r < .55 * far) & (s > .1 * long) & (s < 2.2 * long)
            if near.sum() < 6:  # no skin here: a finger of the usual thickness
                out[f] = p[-1], .15 * long
                continue
            end = float(s[near].max())
            thick = min(float(numpy.median(r[near & (s < .8 * end)])) if (near & (s < .8 * end)).any() else .3 * long, .5 * end)
            out[f] = p[-2] + way * (end - thick), thick
        return out

    def _inside(self, P) -> np.ndarray:
        """Places of the palm's skin, from the wrist in the hand's own frame: what of the hand meets a thing that lies in it."""
        long = float(numpy.linalg.norm(self.knuckles - self.wrist))
        q = (P - self.wrist) @ self.frame
        wide = max(float(numpy.ptp([(p[0] - self.wrist) @ self.frame[:, 1] for f, p in self.joints.items() if f != "thumb"])), .4 * long)
        out = []
        for a in (.35, .5, .65, .8, .95):
            for b in (-.5, -.25, 0.0, .25, .5):
                near = (numpy.abs(q[:, 0] - a * long) < .1 * long) & (numpy.abs(q[:, 1] - b * wide) < .16 * wide) & (q[:, 2] > 0) & (q[:, 2] < self.reach * long)
                if near.any():
                    out.append((a * long, b * wide, float(numpy.quantile(q[near, 2], .8))))
        return numpy.array(out or [(.65 * long, 0.0, .15 * long)])

    def grip(self, which, how):
        """Where the part of the hand is that is put on a place, from the wrist, in the hand's own frame: the "palm", the "fingers"' tips, between
        "pinch"ing thumb and forefinger, or the "wrist"."""
        if which == "wrist":
            return np.zeros(3)
        if which == "palm":
            return self.frame.T @ (.35 * self.wrist + .65 * self.knuckles + .012 * self.palm - self.wrist)
        first, other = ("thumb", "index") if which == "pinch" and "thumb" in self.joints else ("index", "middle" if "middle" in self.joints else "index")
        tips, thick, R = {}, {}, dict(self.turns(how))
        for f in dict.fromkeys((first, other)):
            end, thick[f] = self.flesh[f]
            p = [*self.joints[f][:-1], end]
            M, at = np.eye(3), p[0]
            for b, u, v in zip(self.bones[f], p, p[1:]):
                M = M @ R[b]
                at = at + M @ (v - u)
            tips[f] = at
        a, b = tips[first], tips[other]
        if first == "thumb":  # halfway between the two pads, and as far out of the palm as the one that is further
            mid, low = (a + b) / 2 + T.unit(b - a) * (thick[first] - thick[other]) / 2, np.maximum(a @ self.palm + thick[first], b @ self.palm + thick[other])
            a = mid + (low - mid @ self.palm)[..., None] * self.palm
        else:
            a = (a + b) / 2 + (thick[first] + thick[other]) / 2 * self.palm
        return (a - self.wrist) @ self.frame

    def turns(self, how):
        """Each bone and its rotation in the figure's space, for the numbers of a held hand."""
        spread, order = how.get("spread"), [f for f in ("index", "middle", "ring", "pinky") if f in self.bones]
        for i, f in enumerate(order):
            for k, bone in enumerate(self.bones[f]):
                R = _spun(self.axes[f][k], how[f][:, k])
                if k == 0 and spread is not None:
                    R = _spun(self.palm, spread[:, 0] * (1.5 - i) * self.x) @ R
                yield bone, R
        if "thumb" in self.bones:
            for k, bone in enumerate(self.bones["thumb"]):
                yield bone, _spun(self.axes["thumb"][k], how["thumb"][:, k])


def _rolled(turn):
    """The rotation about a vector by as many radians as it is long."""
    by = np.sqrt((turn * turn).sum(-1) + 1e-12)
    return T.from_axis(turn / by[:, None], by)


def _turn_to(a, b):
    """The shortest turn of one way into another, as a vector as long as its radians."""
    axis = np.cross(a, np.broadcast_to(b, a.shape))
    s = np.sqrt((axis * axis).sum(-1) + 1e-12)
    return axis * (np.arctan2(s, (a * b).sum(-1)) / s)[:, None]


def _spun(axis, by):
    return T.from_axis(np.broadcast_to(axis, (len(by), 3)), by)


def _spun_round(axis, v, by):
    """A way turned about an axis across it."""
    across = v - (v * axis).sum(-1)[:, None] * axis
    return across * np.cos(by)[:, None] + np.cross(axis, across) * np.sin(by)[:, None]


def _goes_out(usual, other, d):
    """Which way an elbow goes out, across the arm's own way `d`: the usual one, and an `other` as far as that lies along the arm, for then it says nothing, and a little further on the elbow would be on
    the arm's other side, in the body."""
    a, b = (v - (v * d).sum(-1)[:, None] * d for v in (usual, other))
    w = np.clip((ELBOW_BOTH[0] - np.sqrt((a * a).sum(-1) + 1e-12)) / (ELBOW_BOTH[0] - ELBOW_BOTH[1]), 0.0, 1.0)
    return T.unit(a + (w * w * (3 - 2 * w))[:, None] * b)


def _else(told, usual):
    """A direction that is told, and as far as it isn't the usual one, so that one goes over into the other."""
    return told + np.maximum(1 - np.linalg.norm(told, axis=1, keepdims=True), 0.0) * usual


def _evenly_round(places) -> list:
    """By how much of each of some places, `(its share, the way to it, how far that is)`, one goes round evenly from one to the next: what of a sum of two ways
    far apart is halfway is passed in no time."""
    if len(places) == 1:
        return [places[0][0]]
    is_ = [np.maximum(s, 0.0) for s, _, _ in places]  # a place that it goes on through has a little less than none of those beside it
    whole = np.maximum(sum(is_), 1e-9)
    mean = sum((s / whole / np.maximum(far, 1e-9))[:, None] * d for s, (_, d, far) in zip(is_, places))
    one = 1 - sum((s / whole) ** 2 for s in is_)
    a = np.arccos(np.clip(1 - np.maximum(1 - (mean * mean).sum(-1), 0.0) / np.maximum(one, 1e-6), -.97, .9998))
    v = [np.sin(s * a) for s, _, _ in places]
    total = np.maximum(sum(v), 1e-9)
    return [x / total for x in v]


def _above(v, soft):
    """As much as a number is above 0, which begins softly."""
    return .5 * (v + np.sqrt(v * v + soft * soft))


def _eased(v, begins, within):
    """How far a number has come from where something begins, within so much, from 0 to 1, soft at both ends."""
    u = np.clip((v - begins) / within, 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


def _over(v, low, high):
    """What of an angle lies past what the eyes reach."""
    return np.where(v > high, v - high, np.where(v < -low, v + low, 0.0))


def _past(v, begins):
    """What of a size lies past where something begins, softly; none of it for a size of 0."""
    soft = lambda d: .5 * (d + np.sqrt(d * d + .02))  # noqa: E731
    return soft(v - begins) - soft(-begins)


def _sooner(v, rate):
    """A share between 0 and 1 as it is `LEADS` seconds later, by how fast it goes: never past either, and as soft in setting out and in coming as itself."""
    v, soon = np.clip(v, 0.0, 1.0), LEADS * np.asarray(rate, float)
    falls = v * np.exp(np.minimum(soon, 0.0) / np.maximum(v, 1e-4))
    return np.where(soon < 0, falls, 1.0 - (1.0 - v) * np.exp(-np.maximum(soon, 0.0) / np.maximum(1.0 - v, 1e-4)))


def _up_to(v, most):
    """`v`, never negative, as it is while it is small, and never more than `most`."""
    x = v / most
    x = x * x
    return v / np.sqrt(np.sqrt(1.0 + x * x))


def _within(v, low, high):
    """An angle that comes to its end softly."""
    lim = np.where(v > 0, high, low)
    u = np.abs(v) / lim
    return np.sign(v) * lim * np.where(u < .8, u, .8 + .2 * np.tanh((u - .8) / .2))


class Gazes:
    """When an act's looks happen, `[(seconds, (goal, share of the head, whether it blinks, that share for the body)), ...]`, a share None where that part stays as it is, and what they come to for `Figure.said`. `was`: of things that it
    has looked at before, which way round (`sides`) and whether it still does as they begin. `trunk`: what its body has come round to by then, the thing and the share,
    where that isn't what the first look says. `left`: what it hasn't turned away from altogether by then, though the first look is at something else."""

    def __init__(self, looks_, was: Mapping = {}, stays: float = 0.0, trunk=None, left=frozenset()):
        self.looks, self.timed, self.was, self.trunk, self.left = looks_, [None] * len(looks_), was, trunk, left
        #: How far the head has come round already, by its looking there for a while, to what it looks at as they begin.
        self.stays = stays
        #: Which way round it goes to what lies behind its back, 1 to its left, -1 to its right.
        self.sides = [0.0] * len(looks_)

    def measured(self, figure, values):
        """By what angle each look goes, found once from where the head is then, and which way round: `values` at the looks' moments."""
        if len(self.looks) < 2 and self.looks[0][1][0] is None:
            return self
        S = figure.rig(figure.said(values, len(self.looks), looks=False), len(self.looks))
        _, frame = figure.middle(S)
        ways = [figure.way_to(g, S, values) for _, (g, *_) in self.looks]
        D = [way[k] for k, way in enumerate(ways)]
        came = None if self.trunk is None else (figure.way_to(self.trunk[0], S, values), self.was.get(self.trunk[0], (0.0,))[0])  # what the trunk has come round to
        asks = [toward(frame[k].T @ d) for k, d in enumerate(D)]
        for k, (s, (g, share, blinks, body)) in enumerate(self.looks):
            yaw, side = asks[k][0], 0.0
            y0, p0 = toward(frame[k].T @ D[max(k - 1, 0)])
            look = lambda far: looks.Look(s, float(np.arccos(np.clip(D[k] @ D[k - 1], -1, 1))), max(share or 0.0, .25) * math.hypot(far, asks[k][1] - p0), blinks)  # noqa: B023, E731
            if g is not None and share is not None:
                last = next((x for x, (_, (_, w, *_)) in zip(self.sides[:k][::-1], self.looks[:k][::-1]) if w is not None), 0.0)
                before = self._since(k, look(yaw - y0).begins)
                if before is not None:  # it looks there still, and goes on round as it does
                    side = before
                elif last * yaw < 0 and 2 * math.pi - abs(yaw) < ON_ROUND[0]:  # by its back rather than all the way round by its front
                    side = last
                elif abs(yaw) > HAS_A_SIDE:
                    side = math.copysign(1.0, yaw)
            self.sides[k] = side
            if k:
                self.timed[k] = look(self._round(yaw, side) - self._round(y0, self.sides[k - 1]))
                if body is not None and came is not None:
                    self.timed[k] = replace(self.timed[k], trunk=max(body, .25) * abs(self._round(yaw, side) - self._round(toward(frame[k].T @ came[0][k])[0], came[1])))
            if body is not None and (k or came is None):
                came = ways[k], side
        return self

    @staticmethod
    def _round(yaw, side):
        """How far aside something is by the way round that is settled."""
        return yaw + 2 * math.pi * side if yaw * side < -sum(BACK_ROUND) else yaw

    def _since(self, k, begins):
        """Which way round it looks already at the thing of a look, as that begins; None if it doesn't look there."""
        g = self.looks[k][1][0]
        for j in range(k - 1, -1, -1):
            _, (h, share, *_) = self.looks[j]
            if share is not None:
                if h == g:
                    return self.sides[j]
                if j and self.timed[j].ends <= begins:  # nothing before that is left
                    return None
        side, there = self.was.get(g, (0.0, False))
        return side if not k and there or g in self.left else None

    def rounds(self):
        """Which way round it looks at each thing that has a side at some time: `{goal: [(from what second on, the side)]}`. It has it as long as anything of the look is
        there, and until the next."""
        out = {}
        for k, (_, (g, share, *_)) in enumerate(self.looks):
            if g is not None and share is not None:
                rows = out.setdefault(g, [(-math.inf, self.was.get(g, (0.0,))[0])])
                if self.sides[k] != rows[-1][1]:
                    rows.append((self.timed[k].begins if k else -math.inf, self.sides[k]))
        return {g: rows for g, rows in out.items() if any(side for _, side in rows)}

    def values(self, t):
        """How much of each thing looked at there is at each moment, and how far the lids are down by going from one to another."""
        out, down = {}, 0.0 * t
        for which in ("eyes", "head", "body"):
            way = [1.0 + 0.0 * t]
            shares = [look[3 if which == "body" else 1] for _, look in self.looks]
            for share, L in zip(shares[1:], self.timed[1:]):
                s = L.eyes(t) if which == "eyes" else 0.0 * t if share is None else L.heads(t) + swings_past(L, t) if which == "head" else L.bodies(t)
                way = [w * (1 - s) for w in way] + [s]
            for k, ((_, (g, *_)), share, w) in enumerate(zip(self.looks, shares, way)):
                if which == "body" and not k and (self.trunk is not None or share is None):
                    g, share = self.trunk or (None, 0.0)
                if which != "eyes" and share is None:  # it stays as it is
                    continue
                at = ("gaze", ("eyes", g) if which == "eyes" else (which, g, share))
                out[at] = out.get(at, 0.0) + w
            if which == "head" or which == "body" and (self.trunk is not None or any(look[3] is None and look[1] is not None for _, look in self.looks)):
                held, last = 0.0, None
                for k, ((_, (g, *_)), share, L, w) in enumerate(zip(self.looks, shares, self.timed, way)):
                    if which == "body" and not k and self.trunk is not None:
                        g, share = self.trunk
                    if g is None or share is None:
                        continue
                    since = 1.0 - (1.0 - self.stays) * (1.0 - looks.smooth(t / STAYS_IN)) if L is None else looks.smooth((t - L.ends) / STAYS_IN)
                    held, last = np.maximum(held, since) if g == last else since, g  # it looks there anew
                    at = ("gaze", ("stays" if which == "head" else "stayed", g))
                    out[at] = out.get(at, 0.0) + w * held
        for g, rows in self.rounds().items():
            side = 0.0 * t + rows[0][1]
            for s, v in rows[1:]:
                side = X.where(t >= s, v, side) if isinstance(t, X.Expr) and s > -math.inf else np.where(np.asarray(t) >= s, v, side) if s > -math.inf else 0.0 * t + v
            out["gaze", ("round", g)] = side
        for L in self.timed[1:]:
            down = np.maximum(down, L.lids(t))
        return out | {("gaze", "down"): down}


def swings_past(look, t):
    """What a head goes past where it looks to as it comes there, and back: a twentieth of a wide way, none of a small one."""
    x = np.clip((t - look.head_begins) / look.head_takes * 1.25 - .55, 0.0, 1.0)
    return .05 * float(looks.smooth((look.head / _D - 10) / 25)) * (16 * x * x * (1 - x) * (1 - x))


# What a figure does by itself, of the time and its seed.
def over_zero(v):
    """What of a number is more than 0, and nothing where it is just about that."""
    return (v + np.sqrt(v * v + 1e-4) - .01) / 2


#: What happens to it at a second and passes by itself, by the word for that (`looks.happens`).
HAPPENS = {"startled": looks.STARTLED, "greets": looks.GREETS}
#: What a greeting does at its most, in the words of poses, part by part of `looks.GREETS`.
GREETS = {"brows": {"brows": {"up": 1.5}}, "lids": {"eyes": {"wide": .5}}, "warm": {"mouth": {"smile": .6}, "eyes": {"smile": .4}}, "head": {"head": {"nod": .06}}}


def happens(word: str, starts, t) -> dict:
    """How far it goes with what startled it, or with greeting somebody, `[(at which second, how much), ...]`, part by part."""
    out = {}
    for at, much in starts:
        for part, v in looks.happens(t, at, HAPPENS[word]).items():
            out["gaze", (word, part)] = np.maximum(out.get(("gaze", (word, part)), 0.0), much * v)
    return out


def breathes(t, seed):
    """What the breath adds to the chest."""
    return 1.35 * (looks.breath(t, seed) - .3)


def breathing(told: dict, own, seed) -> None:
    """Puts how a figure is told to breathe into how full its chest is, `told`. `own`: `(its breath's seconds, how alive it is)`, None for one that doesn't breathe by itself."""
    much, hush, full = (told.pop(c, rest) for c, rest in ((breath.MUCH, 1.0), (breath.HUSH, 0.0), (breath.FULL, 0.0)))
    told.pop(breath.RATE, None)
    c = ("face", ("number", "breath"))
    if own is not None:
        told[c] = told.get(c, 0.0) + own[1] * much * (1.0 - hush) * breathes(own[0], seed)
    if not isinstance(full, float) or full:
        told[c] = told.get(c, 0.0) + feels.FULL * full


def sways(t, seed):
    """How far a held head turns, nods and tilts: it drifts, now and then it settles another way, and it stays upright over a weight that goes to the other leg."""
    stirs = people.stirs(t, seed, "head")
    turn, nod = (by + b * settles(t, seed + at, g) for by, (b, at, g) in zip(stirs, ((.055, 67, .9), (.030, 71, 1.0))))
    return [turn, nod, stirs[2] - .034 * standing.stands(t - .22, seed, ["weight"])["weight"]]


def settles(t, seed, slow):
    """A value that rests near 1 or -1 and goes over to the other in half a second or so."""
    return np.tanh(2.6 * looks.sway(t, seed, slow))


SIDES = standing.SIDES
_FOUR = ("index", "middle", "ring", "pinky")


#: How much shorter than it is an arm that hangs is, for it to come and go by, in arms.
HANGS_BENT = .012


def shifts(t, figure):
    """How the rest of it is never quite still: the chest turns, nods and tilts by it, a hand held up drifts by hundredths of an arm, and brows, lower lids and lips give a little, by the names of what does."""
    seed = figure.seed
    hands = {("gaze", ("hand sway", h.split(" ")[0], k)): v for h in figure._controls.hands for k, v in enumerate((*people.stirs(t, seed, h), HANGS_BENT))}
    for i, h in enumerate(figure._controls.hands):  # now and then the fingers lift, one after the other, and lie down again
        for k in range(4):
            lifts = np.minimum(np.maximum(looks.sway(t - .07 * (k if i else 3 - k), seed + 43 + i, 1.1) - .42, 0.0) / .3, 1.0)
            hands["gaze", ("finger unrest", h.split(" ")[0], k)] = .035 * looks.sway(t, seed + 47 + 5 * i + k, .6) - .13 * lifts * lifts
    how = standing.stands(t, seed)
    if {"leg", "foot", "hips"} <= set(figure.card.body):
        hands["gaze", ("hips sway", 0)] = how["weight"] * .9 + .16 * looks.sway(t, seed + 61, 1.1)
        hands |= {("gaze", ("stands", s, k)): how[s, k] for s in SIDES for k in standing.FEET} | {("gaze", ("hips stir", k)): v for k, v in enumerate(people.stirs(t, seed, "hips"))}
    elif "hips" in figure.card.body and len(figure.legs) > 2:  # on four it leans over to one side
        hands["gaze", ("hips sway", 0)] = .9 * how["weight"]
    if figure._controls.hands:
        hands |= {("gaze", ("stands", s, k)): how[s, k] for s in SIDES for k in standing.HANDS}
    return hands | {("gaze", ("chest sway", k)): by + (b * settles(t - .1, seed + at, g) if b else 0.0) for k, (by, (b, at, g)) in enumerate(zip(people.stirs(t, seed, "chest"), ((.014, 67, .8), (.010, 73, .6), (.0, 61, 1.0))))} | {
        ("face", ("number", n)): a * looks.sway(t, seed + 17 + k, .7) for k, (n, a) in enumerate((("browInnerLiftLeft", .10), ("browInnerLiftRight", .08), ("browOuterUpLeft", .06), ("mouthPressLeft", .07), ("eyeSquintLeft", .06), ("eyeSquintRight", .05))) if not figure._controls.lacks(n)}


#: How much of what a face shows comes and goes while it is held, by which part shows it: the first of these with which the part's name, or the shape's, begins.
HELD_FACE = (("brow", .16, 101), ("eyeSquint", .20, 103), ("eyeWide", .16, 103), ("eye", .16, 103), ("cheek", .22, 107), ("nose", .22, 107), ("mouth", .15, 107))


def held_faces(told: dict, t, seed, alive) -> None:
    """Has what a face shows, `told`, be now a little more and now a little less, brows, lids and mouth each in its own time: a look that is held for seconds is somebody's still. Of nothing it is nothing."""
    waves = {}
    for c, v in told.items():
        name = c[1][1] if c[0] == "face" and isinstance(c[1], tuple) and c[1][0] == "number" else c[0].split(" ")[-1] if isinstance(c[1], tuple) and c[1][0] == "drawing" else None
        if name is None or isinstance(v, float) and not v or (of := next((row for row in HELD_FACE if name.startswith(row[0])), None)) is None:
            continue
        if of[2] not in waves:
            waves[of[2]] = alive * looks.sway(t, seed + of[2], 1.4)
        told[c] = v * (1.0 + of[1] * waves[of[2]])


def calmed(unrest) -> list:
    """What of it gives way as somebody listens hard: not how it stands."""
    return [c for c in unrest if c[1][0] not in ("stands", "hips sway", "hips stir")]


#: What of a mouth's shape is how open it is, which is the sounds' while it speaks.
_OPENS = frozenset(("jawOpen", "mouthClose", "mouthFunnel", "mouthPucker", "mouthNarrow", "mouthStretch", "mouthRollOut", "mouthUpperUp", "mouthLowerDown", "tongueOut"))


def speaks(told: dict, line: Mapping, seen, said) -> None:
    """Puts what a spoken line has of a figure over what its poses say, in `told`: `line`, the channels of a `speech.Spoken`; `seen`, the figure's own unrest,
    which gives way to it; `said`, the shapes of its mouth by their names. A mouth that a pose has open is the line's while it speaks, one that smiles goes on smiling."""
    talk, calm = line.get("talk", 0.0), line.get("calm", 0.0)
    if "talk" in line:
        for c in [c for c in told if c[0] == "mouth" and isinstance(c[1], tuple) and c[1][0] == "drawing"]:
            shape, much = said[c[1][1]], told[c]
            opens = shape.get("jawOpen", 0) > .1
            told[c] = much * (1 - (.9 if opens else .25) * talk)
            for n, v in shape.items() if opens else ():  # a grin's corners stay up as its mouth gives way
                if n not in _OPENS:
                    for k in (n + "Left", n + "Right") if n in SIDED else (n,):
                        w = ("face", ("number", k))
                        told[w] = told.get(w, 0.0) + .65 * v * much * talk
        if (c := ("face", ("number", "jawOpen"))) in told:
            told[c] = told[c] * (1 - .8 * talk)
    if "calm" in line:
        for c in seen:
            told[c] = told[c] * (1 - .55 * calm)
    for name, v in line.items():
        if name in ("talk", "calm", "lids"):
            continue
        if name == "blink":
            c = ("face", ("number", "blink"))
            told[c] = numpy.maximum(told.get(c, 0.0), v)
            continue
        if name == "brow":
            for n, share in (("browInnerLift", .8), ("browOuterUp", 1.0)):
                for s in ("Left", "Right"):
                    c = ("face", ("number", n + s))
                    told[c] = told.get(c, 0.0) + share * v
            continue
        if name == "beat":
            for side in ("right", "left"):
                for k, much in enumerate((0.0, -.02, -.055)):
                    c = ("gaze", ("hand sway", side, k))
                    told[c] = told.get(c, 0.0) + much * v
            continue
        c = {"breath": ("face", ("number", "breath")), "turn": ("gaze", ("sway", 0)), "nod": ("gaze", ("sway", 1)), "tilt": ("gaze", ("sway", 2))}.get(name, ("mouth", ("says", name)))
        told[c] = told.get(c, 0.0) + v


def spoken(figure: "Figure", line, *, push: float = 1.0, beats: float = 1.0, english: bool | None = None, hears: bool = False):
    """What a voice of the scene has of a figure that says it, or hears it (`rig.speech.Spoken`)."""
    from palladion.narration import sounds
    from palladion.rig.speech import Spoken

    if line.entry is None:  # the scene names all its lines that have no voice yet when it is built
        return Spoken([], numpy.zeros(100), [], {}, 0, hears=hears)
    return Spoken(*sounds.of(line, english=english), line.text.split(), figure._controls.shapes["mouth"], figure.seed, push=push, beats=beats, hears=hears)


def darts(seed, seconds):
    """When eyes that rest on something jump, every second or so, and to where: by half a degree on a point, now and then by more, and further on what is wide (`ROAMS`)."""
    rng, at, out = numpy.random.default_rng(seed + 7), 0.0, []
    while at < seconds:
        at += float(rng.gamma(3.0, .28)) + .25
        out.append((at, *(np.clip(rng.normal(0, 1, 2), -2, 2) * (.6 * _D, .4 * _D) * (2.4 if rng.random() < .3 else 1.0))))
    return out


def darting(jumps, t):
    """How far aside and up the eyes are by them."""
    x, y, px, py = 0.0 * t, 0.0 * t, 0.0, 0.0
    for at, a, b in jumps:
        s = looks.smooth((t - at) / .035)
        x, y, px, py = x + (a - px) * s, y + (b - py) * s, a, b
    return x, y


class Carried:
    """The way of what has weight, an arm with its hand: from one stop to the next it sets out softly, is fastest early on and comes in slowly, where a
    `pose.Way` is as quick to stop as to go. `rate`: how fast that way goes instead, in what it is of a second. `passes`: the times between which
    the limb goes on through a place it was told, or comes from there, by any of its ways: what a hand leaves goes in every stretch as what it comes to comes."""

    def __init__(self, way: Way, rate: bool = False, passes=frozenset()):
        self.way, self.rate, self.passes, self.times, self.values, self.first = way, rate, passes, way.times, way.values, way.first
        if rate:
            self.times = numpy.unique(numpy.concatenate([way.times, (way.times[1:] + way.times[:-1]) / 2]))
            self.values = self(self.times)

    def __call__(self, t):
        x, y, m = self.way.times, self.way.values, self.way.slopes
        v = 0.0 * t + (0.0 if self.rate else float(y[0]))
        for i in range(len(x) - 1):
            a, long, go, p, q = (float(k) for k in (x[i], x[i + 1] - x[i], y[i + 1] - y[i], m[i], m[i + 1]))
            if not (go or p or q):
                continue
            u = numpy.minimum(numpy.maximum((t - a) / long, 0.0), 1.0)
            on = p or q or _stretch(x, i) in self.passes
            if self.rate:
                pace = go / long * (6 * u * (1 - u) if long < .1 else (30.0 if on else 60.0 * (1 - u)) * (u * (1 - u)) * (u * (1 - u)))
                if p or q:
                    more = p * (1 - u * (4 - 3 * u)) + q * u * (3 * u - 2) if long < .1 else p * (1 + u * u * (-18 + u * (32 - 15 * u))) + q * u * u * (-12 + u * (28 - 15 * u))
                    pace = pace + (X.where((t > a) & (t <= a + long), more, 0.0) if isinstance(t, X.Expr) else more * ((t > a) & (t <= a + long)))
                v = v + pace
            else:
                v = v + go * (u * u * (3 - 2 * u) if long < .1 else u * u * u * (10.0 + u * (-15.0 + 6.0 * u)) if on else u * u * u * (20.0 + u * (-45.0 + u * (36.0 - 10.0 * u))))
                if p or q:
                    v = v + long * (u * (1 - u) * (p * (1 - u) - q * u) if long < .1 else p * u * (1 + u * u * (-6 + u * (8 - 3 * u))) + q * u * u * u * (-4 + u * (7 - 3 * u)))
        return v


def _stretch(times, i: int) -> tuple:
    return round(float(times[i]), 6), round(float(times[i + 1]), 6)


def round_box(p, q, middle, turn, half, clear=.085):
    """The places by which a hand comes from `p` to `q` without going through a box: none where nothing is in the way, else one or two on its edges, `clear` of
    it. `turn`: the box's own three ways, in columns. A hand that lies on it, or nearly, is beside it."""
    h = np.asarray(half, float) + clear
    a, b = ((np.asarray(v, float) - middle) @ turn for v in (p, q))

    def beside(v):
        if (np.abs(v) >= h).any():
            return v
        k = int(np.argmin(h - np.abs(v)))
        return np.where(np.arange(3) == k, np.copysign(h, v), v)

    def free(u, v):
        """Whether the ways from the points `u` to the points `v` keep out of it."""
        u, d = np.broadcast_arrays(u, v)[0], np.asarray(v) - u
        with np.errstate(divide="ignore", invalid="ignore"):
            inside = h * (1 - 1e-6)
            s, e = (-np.copysign(inside, d) - u) / d, (np.copysign(inside, d) - u) / d
        still = np.abs(d) < 1e-12
        s, e = np.where(still, np.where(np.abs(u) < inside, -np.inf, np.inf), s), np.where(still, np.where(np.abs(u) < inside, np.inf, -np.inf), e)
        return np.minimum(e.min(-1), 1) <= np.maximum(s.max(-1), 0) + 1e-9

    a, b = beside(a), beside(b)
    if free(a, b):
        return np.zeros((0, 3))
    edges = []
    for k in range(3):
        i, j = (k + 1) % 3, (k + 2) % 3
        for x in (-1, 1):
            for y in (-1, 1):
                e = np.zeros((25, 3))
                e[:, k], e[:, i], e[:, j] = np.linspace(-h[k], h[k], 25), x * h[i], y * h[j]
                if a[k] != b[k]:  # and right where the straight way passes
                    e = np.concatenate([e, e[:3]])
                    e[25:, k] = np.clip([a[k], b[k], (a[k] + b[k]) / 2], -h[k], h[k])
                edges.append(e)
    e = np.concatenate(edges)
    out, in_ = np.where(free(a, e), np.linalg.norm(e - a, axis=1), np.inf), np.where(free(e, b), np.linalg.norm(e - b, axis=1), np.inf)
    best = e[[int(np.argmin(out + in_))]] if np.isfinite(out + in_).any() else None
    if best is None:
        u, v = e[np.isfinite(out)], e[np.isfinite(in_)]
        if not len(u) or not len(v):
            return np.zeros((0, 3))
        far = np.linalg.norm(u[:, None] - v[None], axis=2) + out[np.isfinite(out)][:, None] + in_[np.isfinite(in_)][None]
        far = np.where(free(u[:, None], v[None]), far, np.inf)
        i, j = np.unravel_index(int(np.argmin(far)), far.shape)
        best = np.stack([u[i], v[j]]) if np.isfinite(far[i, j]) else np.zeros((0, 3))
    return best @ np.asarray(turn, float).T + middle


def _nth_blow(k: int, of: int) -> float:
    """How hard one of several blows is by itself."""
    return BLOWS[k % len(BLOWS)] if k < of - 1 or k == 0 else LAST_BLOW


def _thrown(ways: dict, hits, has, leg: float) -> dict:
    """The ways of an act in which hands hit something, `(a hand, a second)`, with what the body gives to that besides what the poses say of it: no two blows alike, and the last of several the hardest."""
    out, (sets_out, back, rests) = dict(ways), THROWN
    for hand in dict.fromkeys(h for h, _ in hits):
        side, at = hand.split(" ")[0], sorted(t for h, t in hits if h == hand)
        for (part, way), (up, on) in THROWS.items():
            c = (part if part != "shoulder" else f"{side} {part}", way)
            if not has(c[0]) or way == "z" and not leg:
                continue
            up, on = (v * leg if way == "z" else v for v in (up, on))
            x = numpy.array([at[0] - sets_out, *(v for t in at for v in (t - back, t)), at[-1] + rests])
            much = numpy.array([_nth_blow(k, len(at)) for k in range(len(at))]) * [min(hits[hand, t], 1.5) for t in at] * (-1.0 if way == "turn" and side == "right" else 1.0)
            y = numpy.array([0.0, *(v * m for m in much for v in (up, on)), 0.0])
            keep = numpy.r_[True, numpy.diff(x) > .02]
            blow, was = Way(x[keep], y[keep], numpy.zeros(int(keep.sum()))), out.get(c, Way(numpy.zeros(1), numpy.zeros(1), numpy.zeros(1)))
            if type(was) is not Way:
                continue
            if x[0] < 0:
                blow = Way(numpy.r_[0.0, blow.times[blow.times > 0]], numpy.r_[0.0, blow.values[blow.times > 0]], numpy.zeros(int((blow.times > 0).sum()) + 1))
            t = numpy.union1d(was.times, blow.times)
            y, m = was(t) + blow(t), sum((w(t + 1e-5) - w(t - 1e-5)) / 2e-5 for w in (was, blow))
            m[numpy.r_[False, numpy.diff(y) == 0] | numpy.r_[numpy.diff(y) == 0, False]] = 0.0
            m[0] = m[-1] = 0.0
            out[c] = Way(t, y, m, was.first)
    return out


def _struck(ways: dict, hits) -> tuple:
    """The ways of an act in which limbs hit what they come to, `(a limb, a second)`: there at that very second and the faster the nearer, where a way comes in slowly otherwise and a little later; and
    those ways without that, for what a hand does by how fast it goes, a bow and a wrist that comes after: straight, it hits."""
    out, struck = dict(ways), {}
    for limb, t in sorted(hits):
        for c, w in out.items():
            if c[0] not in (limb, limb.replace(" hand", " elbow")) or type(w) is not Way:
                continue
            x, y, m = w.times.copy(), w.values, w.slopes.copy()
            j = next((j for j in range(1, len(x)) if -1e-6 <= x[j] - t < .13 and y[j] != y[j - 1] and x[j - 1] < t - .05), None)
            if j is None:
                continue
            if not m[j - 1] and x[j - 1] < t - STRIKES:  # it stands until then, and all that it leaves goes in the same time
                if j == 1 or y[j - 2] == y[j - 1]:
                    x[j - 1] = t - STRIKES
                else:
                    x, y, m, j = numpy.insert(x, j, t - STRIKES), numpy.insert(y, j, y[j - 1]), numpy.insert(m, j, 0.0), j + 1
            x[j], m[j] = t, 2.6 * (y[j] - y[j - 1]) / (t - x[j - 1])
            out[c] = Way(numpy.insert(x, j + 1, t + .002), numpy.insert(y, j + 1, y[j]), numpy.insert(m, j + 1, 0.0), w.first)
            struck.setdefault(c, []).append(t)
    softly = {}
    for c, at in struck.items():
        x, y, m = out[c].times, out[c].values, out[c].slopes
        hit = numpy.isin(x, at)
        goes = numpy.where(hit[1:], 0.0, numpy.diff(y))
        softly[c] = Way(x, numpy.concatenate([[0.0], numpy.cumsum(goes)]), numpy.where(hit, 0.0, m), out[c].first)  # of which only how it changes counts
    return out, softly


def carried(ways: dict, limbs_, hands, softly: Mapping = {}) -> dict:
    """The ways of an act, with those of limbs as things go that have weight, and of hands how fast they go from one place to the next, but where they hit something (`softly`, of `_struck`)."""
    out, passes = {}, {}
    for c, w in ways.items():
        if c[0] in limbs_ and type(w) is Way:
            passes.setdefault(c[0], set()).update(_stretch(w.times, i) for i in range(len(w.times) - 1) if w.slopes[i] or w.slopes[i + 1])
    for c, w in ways.items():
        if c[0] in limbs_ and type(w) is Way:
            out[c] = Carried(w, passes=passes[c[0]])
            if c[0] in hands and isinstance(c[1], tuple) and c[1][0] == "on" and numpy.any(w.values != w.values[0]):
                out[c[0], ("rate", c[1][1])] = Carried(softly.get(c, w), rate=True, passes=passes[c[0]])
        else:
            out[c] = w
    return out


def went(way, t):
    """A `pose.Way` as an expression of the time: where it begins, and each stretch in which it moves as far as it has gone."""
    if isinstance(way, Carried):
        return way(t)
    v = float(way.values[0])
    for a, b, to, (p, q, r) in way.parts():
        u = numpy.minimum(numpy.maximum((t - a) / (b - a), 0.0), 1.0)
        came = float(way.values[numpy.searchsorted(way.times, a, "right") - 1])
        v = v + (to - came) * (((r * u + q) * u + p) * u)
    return v


def not_wide(values, controls):
    """What is left of the blinks that come by themselves: none while the eyes are wide with surprise."""
    wide = [values[c] for eye in controls.pairs.get("eyes", ()) if (c := (eye, ("drawing", "wide"))) in values]
    return 1.0 - np.minimum(np.maximum(2.5 * sum(wide) / len(wide) - .5, 0.0), 1.0) if wide else 1.0


class Acting:
    """Poses at their seconds, as a figure goes through them: `girl.act({0: BENT, 4.4: {"gaze": clock}})`.

    A change takes no longer than `within` (seconds, or a dict by part), and until then she holds still; a moment that is a pair, `(5.2, 6.4)`,
    says when a change begins and when it is there. `overlap`: how much later than the eyes each part comes. `blinks`: moments at which she
    blinks; `alive` (0 to 1): breath, blinks of her own, and the small unrest of eyes, head and body; `blinking` 0: without those blinks. `says`, `hears`: a voice of the scene that it says or
    hears from the act's start, or several by when each begins, `says={.5: line}`, as `P.Says` and `P.Hears` play them."""

    def __init__(self, figure: Figure, poses: Mapping, *, within=None, overlap=None, push: float = 0.0, blinks=(), alive: float = 1.0, blinking: float = 1.0, seconds: float | None = None, says=None, hears=None):
        self.figure, self.alive = figure, float(alive)
        voices = [(float(at), line, which) for lines, which in ((says, False), (hears, True)) if lines is not None for at, line in (lines.items() if isinstance(lines, Mapping) else ((0.0, lines),))]
        self._voices = [(at, line) for at, line, _ in voices]
        self.lines = [(at, spoken(figure, line, hears=which)) for at, line, which in voices]
        c, keys, begins, gazes = figure._controls, {}, {}, []
        poses = {tuple(map(self._second, at)) if isinstance(at, tuple) else self._second(at): p for at, p in poses.items()}
        said = {at: dict((p if isinstance(p, Pose) else c.pose(p))._says) for at, p in poses.items()}
        last = lambda at: float(at[1] if isinstance(at, tuple) else at)  # noqa: E731
        if figure.greets_whom is not None:
            starts = [(last(at), says["gaze", "startled"]) for at, says in said.items() if ("gaze", "startled") in says]
            greets = dict(figure.greets_whom({last(at): dict(says) for at, says in said.items()}, [(last(at), (says["gaze", "at"][0],)) for at, says in said.items() if ("gaze", "at") in says], starts))
            said = {at: {**says, ("gaze", "greets"): greets[last(at)]} if last(at) in greets else says for at, says in said.items()}
        self.starts, self.greets = ([(last(at), says.pop(("gaze", word))) for at, says in said.items() if ("gaze", word) in says] for word in HAPPENS)
        blinks = (*blinks, *(at + looks.STARTLED_LIDS for at, much in self.starts if much > .1))
        look_anew({at[1] if isinstance(at, tuple) else at: says for at, says in said.items()}, figure.stands)
        felt = figure.feels({float(at[1] if isinstance(at, tuple) else at): says for at, says in said.items()}, {float(at[1]): float(at[0]) for at in said if isinstance(at, tuple)}, figure.stands, within=within, overlap=overlap, push=push)
        for at, says in said.items():
            start, t = at if isinstance(at, tuple) else (None, at)
            if ("gaze", "at") in says:
                gazes.append((float(t), says.pop(("gaze", "at"))))
            for held in [k for k in says if isinstance(k[1], tuple) and k[1][0] == "holds"]:
                del says[held]  # a thing in a hand is the scene's: `stage.Figure`
            keys[float(t)] = Pose(says, c)
            if start is not None:
                begins[float(t)] = float(start)
        self.seconds = float(seconds if seconds is not None else max([max(keys, default=0.0) + .6, *(at + L.long + .4 for at, L in self.lines)]))
        self.ways = figure.ways(keys, figure.stands, within=within, overlap=overlap, push=push, begins=begins, off=figure.keeps_off) | felt
        gazes = sorted(((t, (g, head, b and not any(0 <= t - at < .8 for at, _ in self.starts), body)) for t, (g, head, b, body) in gazes), key=lambda g: g[0])
        self.gaze = Gazes(gazes if gazes and gazes[0][0] <= 0 else [(0.0, (None, 0.0, True, 0.0)), *gazes])
        #: What moves of the places that a hand goes to or a gaze, by its goal.
        self.moving = [g for g in dict.fromkeys([*(g for _, (g, *_) in self.gaze.looks), *(w[1] for _, w in self.ways if isinstance(w, tuple) and w[0] in ("on", "against"))]) if g is not None and callable(g.at)]
        self.gaze.measured(figure, self.values(np.array([max(s, 0.0) for s, _ in self.gaze.looks])))
        turns = [L.begins for L in self.gaze.timed[1:] if L.deep > .3]
        self._told = set(blinks)
        self.blinks = sorted([*blinks, *(looks.blinks(figure.seed, self.seconds + 1, self.alive, (*blinks, *turns)) if blinking > .5 else ())])
        self._darts = darts(figure.seed, self.seconds + 1) if self.alive else ()

    def _second(self, at) -> float:
        """A pose's moment as a second of the act: a number, or a word of a line that it says or hears."""
        if isinstance(at, (int, float, np.integer, np.floating)):
            return at
        from palladion.narration.narration import FLICKS_PER_SECOND, NarrationCue

        begins = next((s for s, line in self._voices if isinstance(at, NarrationCue) and line is at.narration), None)
        if begins is None:
            raise ValueError(f"{at!r} as a pose's moment: an act that is looked at alone knows seconds, and the words of the lines given to it: `says=line`, `hears=line`, or `says={{.5: line}}`")
        return begins + (at.offset or 0) / FLICKS_PER_SECOND + float(at.later)

    def told(self, t):
        return t if isinstance(t, X.Expr) else np.atleast_1d(np.asarray(t, float))

    def values(self, t):
        """What its poses come to, and where what moves is."""
        t = self.told(t)
        if isinstance(t, X.Expr):
            return {c: went(w, t) for c, w in self.ways.items()} | happens("startled", self.starts, t) | happens("greets", self.greets, t) | {("place", (g, i)): X.lift(v) for g in self.moving for i, v in enumerate(g.at(t))}
        out = {c: w(t) for c, w in self.ways.items()} | happens("startled", self.starts, t) | happens("greets", self.greets, t)
        for g in self.moving:
            p = np.broadcast_to(np.asarray(g.at(t), float), (len(t), 3))
            out |= {("place", (g, i)): p[:, i] for i in range(3)}
            if hasattr(g.at, "ways"):  # and how it is turned, where two are joined
                out |= {("place", (g, 3 + 3 * k + i)): np.full(len(t), x) for k, way in enumerate(g.at.turned()) for i, x in enumerate(self.figure._to_own[0] @ way)}
        return out

    def inputs(self, t):
        """All that `Figure.said` takes, at each moment: of the time alone."""
        t = self.told(t)
        values, seed = self.values(t) | self.gaze.values(t), self.figure.seed
        b, w = ("face", ("number", "blink")), ("face", ("number", "breath"))
        down = values.get(b, 0.0) + 0.0 * t
        own = [not_wide(values, self.figure._controls), 1.0 - values.get(feels.STARES, 0.0), *(1.0 - L.at(t - at).get("lids", 0.0) for at, L in self.lines)]
        for at in self.blinks:
            down = np.maximum(down, looks.blink(t, at) * (1.0 if at in self._told else math.prod(own)))
        values[b] = down
        breathing(values, (self._breath(t), self.alive) if self.alive else None, seed)
        if self.alive:
            values |= {("gaze", ("sway", k)): self.alive * v for k, v in enumerate(sways(t, seed))}
            for c, v in shifts(t, self.figure).items():
                values[c] = values.get(c, 0.0) + self.alive * v
            values |= {("gaze", ("dart", i)): self.alive * v for i, v in enumerate(darting(self._darts, t))}
            values |= {("gaze", ("wide", g)): g.wide for _, (g, *_) in self.gaze.looks if g is not None and g.wide}
        for at, line in self.lines:
            speaks(values, line.at(t - at), [("gaze", ("sway", k)) for k in range(3)] + calmed(shifts(t, self.figure)) if self.alive else (), self.figure._controls.shapes["mouth"])
        feels.given(values, t, seed)
        if self.alive:
            held_faces(values, t, seed, self.alive)
        return values

    def _breath(self, t):
        """The seconds of its breath, which goes faster and slower as it is told."""
        if (rate := self.ways.get(breath.RATE)) is None:
            return t
        at = np.arange(0.0, self.seconds + 30.0, 1 / 60)
        gone = numpy.concatenate([[0.0], numpy.cumsum(rate(at[:-1] + 1 / 120)) / 60])
        return X.sampled(X.SampledTable(0.0, float(at[-1]), gone[:, None]), t, 0) if isinstance(t, X.Expr) else numpy.interp(t, at, gone)

    def said(self, t):
        return self.figure.said(self.inputs(t), len(self.told(t)))

    def state(self, t):
        return self.figure.rig(self.said(t), len(self.told(t)))

    def points(self, mesh, t, until="cage"):
        return self.figure.file.skins.points(mesh, self.state(t), until)

    def where(self, part, t):
        """Where a part of it is at a second of the act, `"head"`, `"right hand"`, in the scene: `girl.act(POSES).where("head", 15)`."""
        F = self.figure
        S, at = self.state([float(t)]), None
        if part in F.own_places:
            at = F.own_places[part](S)[0]
        elif part in F.chains:
            at = S.matrix(F.chains[part].limb.bones[-1])[0, :3, 3]
        else:
            name, _, side = part.partition(" ")[::-1] if part.startswith(("left ", "right ")) else (part, "", None)
            bone = F.card.body.get(name)
            if bone is None:
                raise ValueError(f"where: {F.name!r} has no {part!r}; there are {', '.join(map(repr, [*F.card.body, *F.chains, *F.own_places]))}")
            at = S.matrix(bone[-1][0] if isinstance(bone, list) else F.card.side(bone, side or "left"))[0, :3, 3]
        return tuple(round(float(v), 3) for v in np.asarray(F._to_scene(at)).reshape(-1))

    def strip(self, start=0.0, stop=None, every=.125, path=None, columns=8, size=240, of="face", wide=None, aside=.22, eye=None, names=True):
        """Consecutive moments of it, each with its second and what moves: `of` the face or another part, as `view` has it, or by an `eye` of your own
        (one, or one for each moment)."""
        t = np.arange(start, (self.seconds if stop is None else stop) + 1e-6, every)
        S = self.state(t)
        F = self.figure
        eyes = eye if eye is not None else F.view(S, of, wide, aside)
        words = [f"{x:.2f}" for x in t]
        if names:
            words = [w + self.moves(x, every) for w, x in zip(words, t)]
        page = sheet.page(sheet.shots(F.file, S, eyes, size, size, hidden=F.card.hidden), words, columns)
        if path:
            draft.write_png(path, page)
        return page

    def moves(self, t, every):
        """What has changed since the moment before, in words, and what it is by now."""
        t, first = max(t - every, 0.0), t - every < 0
        every = 0.0 if first else every
        a, b, out = self.values(t), self.values(t + every), {}
        for c in self.ways:
            x, y = float(a[c][0]), float(b[c][0])
            what = c[1]
            if c[0] == feels.FELT:
                continue
            if abs(x - y) > .02 and not (isinstance(what, tuple) and what[0] in ("on", "by", "half", "held", "with", "along", "was", "fingers", "palm", "bows", "sinks", "readies", "drawn", "fitted", "eased", "joint", "leans") or isinstance(what, tuple) and what[0] == "drawing" and what[1] in ("rest", "relaxed")):
                part = "" if c[0] == "face" else c[0] + " "
                out[f"{part}{what if isinstance(what, str) else what[1]}"] = y
            elif abs(x - y) > .02 and what[0] != "drawing":
                out[c[0]] = None
        for k in [k for k in out if k.startswith("left ")]:  # both sides at once
            two = k[5:].split(" ")
            if out.get("right " + k[5:], 1e9) == out[k]:
                out[" ".join([two[0] + "s", *two[1:]])] = out.pop(k)
                del out["right " + k[5:]]
        out = [k if v is None else f"{k} {v:.2f}" for k, v in out.items()]
        for (at, _), L in zip(self.gaze.looks, self.gaze.timed):
            if L is not None and L.begins <= t + every and L.ends > t:
                out.append("looks")
        if any(at - .075 < t + every and at + .2 > t for at in self.blinks):
            out.append("blinks")
        return "\n" + "\n".join(out[:3]) if out else ""


__all__ = ["Acting", "Figure"]
