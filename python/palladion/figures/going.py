"""How a figure gets along that has no legs in pairs: on wheels, as a snake or a train, in hops, through the air, on one leg or three. Its card says it, `[goes]`:

    rolls = ["wheel left", "wheel right"]       # each turns about its own x as the ground goes by under it; its size is its height above the ground, or `{ "wheel left" = .3 }`
    steers = ["fork"]                           # turns about its own z to where the way takes it
    follows = [["car 1", "car 2"]]              # chains, from the front backward, that lie along the way that it has come
    weaves = [.12, .7]                          # the way winds to both sides by the first, once in every so many metres
    hops = { each = .3, high = .1, with = "crouches" }     # what it is before a leap and after it, a word of [own]
    flies = true                                # its way goes through the air, and it leans into its bends
    flies = { opens = "wings open", with = "in flight", beats = { flaps = .4 }, pace = 4 }    # one that walks as well: it readies itself, takes off, lands and shuts its wings
    lands = false                               # one that `flies = true` and has nothing to stand on: it neither lands nor sits (`never_lands`)
    with = "in flight"                          # a word it holds while it moves
    beats = { flaps = .4 }                      # a word of [own] that goes to and fro, once in so many seconds; { metres = .2 } by the way; { seconds = .4, after = .25, much = .5 } by half and a quarter of a beat sooner
    waves = { tail = { bones = ["t1", "t2"], turn = "z", much = .4, each = .8, long = 1.0 } }    # goes along a chain
    strokes = { span = .72, weight = .3 }       # of one that `flies`, beside its `beats`: it beats, glides and folds its wings as its way asks (`wingbeats.py`), and no longer evenly
    pace = 1.5                                  # metres a second

`beats` and `waves` are for those on pairs of legs too. All of it is worked out from one thing, how the figure is moved over the ground, in numpy as one table, as a walk's
steps are (`walking.Way`); so a wheel neither slips nor lags behind, whatever the way."""

from __future__ import annotations

import dataclasses
import functools
import itertools
import math
from collections.abc import Mapping

import numpy as np

from palladion.rig import walk as G
from palladion.rig.paces import blend, over

from . import turns as T
from . import wingbeats

RATE, GRAVITY = 120, 9.81
#: Seconds in which it comes to its pace and to a stand, and the seconds that a hop crouches and lands.
EASES, CROUCHES, LANDS = .7, .22, .16
#: How far a word of a hop goes beyond none as it leaves the ground, and how much of it is there as it lands.
STRETCH, GIVES = .45, .8
FLIES = ("opens", "with", "beats", "strokes", "pace", "bend")
KINDS = ("rolls", "steers", "follows", "weaves", "hops", "flies", "lands", "with", "beats", "strokes", "waves", "pace", "bend")


@dataclasses.dataclass(frozen=True)
class Travel:
    """A way of getting along, against what its card says: how many times as fast, as high, as far for each hop or step, and as much of its beats and waves."""

    pace: float = 1.0
    high: float = 1.0
    each: float = 1.0
    much: float = 1.0
    eases: float = 1.0

    def but(self, **more) -> Travel:
        return dataclasses.replace(self, **more)

    def pushed(self, push: float) -> Travel:
        return Travel(*(1 + (v - 1) * push for v in dataclasses.astuple(self))) if self != Travel() else self.but(high=push, much=push)


TRAVELS = {"usual": Travel(), "slow": Travel(pace=.55, high=.7, eases=1.4), "hurried": Travel(pace=1.7, high=.85, each=1.15, eases=.6), "tired": Travel(pace=.6, high=.5, each=.75, much=.6, eases=1.5),
           "happy": Travel(pace=1.15, high=1.5, much=1.3, eases=.8), "sneaky": Travel(pace=.45, high=.35, each=.6, much=.5, eases=1.3), "heavy": Travel(pace=.7, high=.55, each=.8, eases=1.8)}


#: Of one that walks and flies: how steeply its flight may lean into a bend, how long it readies itself and shuts its wings again, in beats and at least in
#: seconds, and how far down and how long its legs are held behind it, a front one and another.
BANKS, READIES, SETTLES, TRAILS = 1.0, (1.1, .30), (1.0, .35), ((.95, .55), (.16, .93))
#: The same of one that uses its wings as its way asks, `strokes`: a front leg, a long one and one that goes into its feathers, and up to how long that is, in its height.
TUCKS, SHORT = ((.95, .55), (.06, .99), (.30, .55)), .30
#: How it leaves the ground: how far it goes down before, in legs, and until how high its feet stay there; and how it comes to it: from how many seconds before its breast is up and
#: its feet come forward, and how far, in legs. How far its feet tip over their toes as they leave, and by how many seconds one leaves after the other.
SPRINGS, PUSHES, REARS, REACHES, TIPS, LATER = .40, .34, .95, .30, .7, .05
#: How high it flies. What of it comes lowest, at the bottom of a beat, keeps `OVER` of its height from the ground, and itself it is `LEAST` of that up; between two places
#: that it stands on it goes `MORE` higher for each metre between them, and never by more than so many times its height.
OVER, LEAST, MORE = .12, .35, (.12, 2.0)
#: How steeply, metres up for one ahead: as it leaves the ground and as it comes down to it, by its wings' room, and beyond that as it climbs and as it glides.
LEAPS, DROPS, CLIMBS, GLIDES = .9, .7, .35, .25
#: So much of a beat its wings are looked at with, and its breast so far up (`stroke`); how near they may come to what it stands on, in its heights; and how hard it is thrown
#: up or down on its way at most, against its weight.
BEATEN, NOSES, NEAR, THROWN = (0.0, .5, 1.0, 1.5), (-.3, 0.0, .2, .5), .03, 1.5


def says(F, air: bool = False) -> dict:
    """Its card's `[goes]`, looked through. Of one that walks and flies, how it does the one, or in the `air` the other."""
    goes, bones = dict(F.card.data.get("goes", {})), F.rig.bones
    if isinstance(flies := goes.get("flies"), Mapping):
        if odd := sorted(set(flies) - set(FLIES)):
            raise KeyError(f"the card's [goes] says {odd[0]!r} of how it flies: it has {', '.join(FLIES)}")
        for w in (flies.get("opens"), flies.get("with")):
            if w is not None and w not in F.card.own:
                raise KeyError(f"the card's [goes] speaks of {w!r}, which is no word of its [own]: there are {', '.join(F.card.own) or 'none'}")
        goes = {"flies": dict(flies), **{k: v for k, v in flies.items() if k in ("beats", "strokes", "pace", "bend")}} if air else {k: v for k, v in goes.items() if k != "flies"}
    if odd := sorted(set(goes) - set(KINDS)):
        raise KeyError(f"the card's [goes] says {odd[0]!r}: it has {', '.join(KINDS)}")
    if "lands" in goes and (goes["lands"] is not False or goes.get("flies") is not True):
        raise ValueError("the card's [goes] says `lands = false`, or nothing of it, and of one that `flies = true`")
    rolls = goes.get("rolls", ())
    goes["rolls"] = dict(rolls) if isinstance(rolls, Mapping) else dict.fromkeys([rolls] if isinstance(rolls, str) else rolls)
    goes["steers"] = [s] if isinstance(s := goes.get("steers", []), str) else list(s)
    follows = goes.get("follows", [])
    goes["follows"] = [list(follows)] if follows and all(isinstance(b, str) for b in follows) else [list(c) for c in follows]
    hops = goes.get("hops")
    goes["hops"] = None if hops in (None, False) else {} if hops is True else dict(hops)
    beats, waves = goes.get("beats", {}), goes.get("waves", {})
    goes["beats"] = {w: dict(b) if isinstance(b, Mapping) else dict(seconds=float(b)) for w, b in beats.items()}
    goes["waves"] = {n: dict(w) for n, w in waves.items()}
    for b in [*goes["rolls"], *goes["steers"], *(b for c in goes["follows"] for b in c), *(b for w in goes["waves"].values() for b in w["bones"])]:
        if b not in bones:
            raise KeyError(f"the card's [goes]: the rig has no bone {b!r}")
    for w in [*goes["beats"], *([goes["with"]] if "with" in goes else []), *([goes["hops"]["with"]] if goes["hops"] and "with" in goes["hops"] else [])]:
        if w not in F.card.own:
            raise KeyError(f"the card's [goes] speaks of {w!r}, which is no word of its [own]: there are {', '.join(F.card.own) or 'none'}")
    for name, b in goes["beats"].items():
        if set(b) - {"after", "much"} not in ({"seconds"}, {"metres"}):
            raise ValueError(f"the card's [goes]: {name!r} beats once in so many `seconds`, or `metres`")
    return goes


def of_its_own(F) -> bool:
    """Whether it goes some other way than on pairs of legs."""
    goes = says(F)
    if goes["hops"] is not None or any(goes.get(k) for k in ("rolls", "follows", "flies")):
        return True
    legs = _legs(F)
    by: dict = {}
    for name in legs:
        by.setdefault(name.removeprefix("left").removeprefix("right"), []).append(name)
    return bool(legs) and any(len(two) != 2 for two in by.values())


def takes_off(F) -> bool:
    """Whether it walks, and flies as well."""
    return isinstance(F.card.data.get("goes", {}).get("flies"), Mapping)


def never_lands(F) -> bool:
    """Whether its card says that it is on the wing for good. One that merely goes along a way through the air, `flies = true`, may stop anywhere and be set down."""
    return F.card.data.get("goes", {}).get("lands") is False


def aloft_for_good(name: str) -> str:
    """What one says to whoever would have it stand, walk or sit."""
    return f"{name} flies only and cannot land, walk or sit. For a landing, ask for wings=2 without lands=False and show separate legs and feet."


def _legs(F) -> dict:
    """What it stands on, however many, by name: where the end of each is at rest, and how long the leg is."""
    out = {leg.name: (leg.end, leg.long) for leg in F.legs}
    return out | {n: (np.asarray(c.end, float), c.long) for n, c in F.chains.items() if c.limb.stands}


def size_of(F) -> tuple[float, float, float]:
    """How high its lowest point is at rest, how tall it is, and how far before its middle it goes."""
    P = F.points
    return float(P[:, 2].min()), float(np.ptp(P[:, 2])), max(-float(P[:, 1].min()), 0.0)


def guide(F, goes=None) -> np.ndarray:
    """What of it goes along the way, x and y at rest: its middle, or the front of what follows."""
    chains = (goes or says(F))["follows"]
    return F.rig.bones[chains[0][0]]["rest"][:2, 3] * (0, 1) if chains else np.zeros(2)


def _aloft(F, goes, hard, gone, s, up, on, shown, drawn, nod=0.0, *, lives: bool) -> dict:
    """What one that walks and flies does with its body in the air. `gone`: the seconds that it has beaten its wings for, and `s` the metres; `hard`: how much of a beat;
    `up`, `on`, `shown` and `drawn`: how far it is in the air, its wings are open, they beat, and its legs are behind it; `nod`: how far its breast is up, and its legs down with the rest."""
    rows, takes, tall = {}, goes["flies"], size_of(F)[1]
    beats = goes["beats"]
    for word, of in beats.items() if not lives else [b for b in beats.items() if b[0] not in wingbeats.WORDS]:
        turns = gone / of["seconds"] if "seconds" in of else np.abs(s) / of["metres"]
        rows["word", word] = float(of.get("much", 1.0)) * hard * np.cos(2 * np.pi * (turns + float(of.get("after", 0.0)))) * shown
    first = _beat(goes)
    if word := takes.get("opens"):  # at once, and a little less on every upstroke
        rows["word", word] = on if lives else on - .12 * hard * (1 - np.cos(2 * np.pi * (gone / first + .25))) * up
    if word := takes.get("with"):
        rows["word", word] = up
    tops = {n: F.rig.bones[F.chains[n].limb.bones[0]]["rest"][:3, 3] for n in F.chains if F.chains[n].limb.stands}
    middle = np.mean([p[1] for p in tops.values()]) if tops else 0.0
    front = {n for n, p in tops.items() if p[1] < middle - .05 * tall}
    for n, top in tops.items():
        chain = F.chains[n]
        falls, reach = TRAILS[0 if n in front else 1] if not lives else TUCKS[0 if n in front else 1 if chain.long > SHORT * tall else 2]
        falls = falls + nod
        at = top[:, None] + chain.long * reach * np.array([0 * falls, np.cos(falls), -np.sin(falls)]).reshape(3, -1) - np.asarray(chain.end)[:, None]
        rows[n, "y"], rows[n, "z"], rows[n, "nod"] = at[1] * drawn, at[2] * drawn, -(1.0 if n in front else 1.9 if not lives else 2.7) * drawn
    if not lives:
        rows["hips", "z"] = -.05 * tall * hard * up * np.cos(2 * np.pi * gone / first)  # each stroke lifts it
    return rows


def _beat(goes) -> float:
    """The seconds of its first beat."""
    return float(next(iter(goes["beats"].values()), {}).get("seconds", .4))


@functools.lru_cache(None)
def stroke(F, *, even=False) -> tuple:
    """Of one that walks and flies, looked at with its wings at every height of a beat: how much room under where it would stand they need for each of `BEATEN` and of `NOSES`,
    less than none where they stay above it; the same of the rest of it as it flies level; and how far out a wing goes."""
    from .stage import _kept

    def make():
        goes, (low, tall, _), n = says(F, True), size_of(F), 12
        lives = not even and bool(goes.get("strokes"))
        q, one, P = np.arange(n) / n, np.ones(n), {}
        far = max((b["metres"] for b in goes["beats"].values() if "metres" in b), default=0.0)
        for hard, nose in itertools.product(BEATEN, NOSES):
            rows = {("walk", k): v for k, v in _aloft(F, goes, hard * one, q * _beat(goes), q * far, one, one, one, one, lives=lives).items()}
            if lives:
                rows |= {("walk", ("word", w)): v for w, v in wingbeats.poses(goes["strokes"], hard, n).items() if w in F.card.own}
            rows |= {("walk", ("held", "")): one, ("walk", ("hips", "nod")): nose * one}
            S = F.rig(F.said(rows, n), n)
            P[hard, nose] = np.concatenate([F.file.skins.points(m, S, "skin") for m in F.file.skins.meshes if m not in F.card.hidden] or [np.stack([S.matrix(b)[:, :3, 3] for b in F.rig.bones], 1)], 1)
        level = P[1.0, 0.0]
        moved = level - level[:1]
        wing = np.linalg.norm(moved - np.median(moved, axis=1, keepdims=True), axis=2).max(0) > .03 * tall  # what goes otherwise than the most of it
        wing = wing if wing.any() and not wing.all() else np.ones(len(wing), bool)
        need = np.array([[low - P[hard, nose][:, wing, 2].min() for nose in NOSES] for hard in BEATEN])
        return np.maximum.accumulate(need), float(low - level[:, ~wing if not wing.all() else wing, 2].min()), float(np.abs(level[:, wing, 0]).max())
    return _kept("stroke", (F.file.key, repr(F.card.data.get("goes")), sorted(F.card.hidden), even), make, ("skins", "figure", "bones", "limbs", "card", "files", "turns", "going", "wingbeats"))


@functools.lru_cache(None)
def _tail(F) -> tuple[np.ndarray, np.ndarray]:
    """How far what is behind its legs is above the ground, a little less, as it stands with its breast so far up."""
    P, noses, hips = F.points, np.linspace(0, 1.2, 13), F.card.body.get("hips")
    top = F.rig.bones[hips]["rest"][:3, 3] if hips else P.mean(0)
    P = P[P[:, 1] > top[1] + .3 * (P[:, 1].max() - top[1])] - top
    low, tall, _ = size_of(F)
    return noses, np.minimum.accumulate([(P[:, 2] * np.cos(a) - P[:, 1] * np.sin(a)).min() for a in noses]) + top[2] - low - .03 * tall


def _needs(need, nod):
    """The room under its wings for each of `BEATEN`, at every moment that its breast is so far up."""
    return np.stack([np.interp(nod, NOSES, row) for row in need], 1)


def _about(a):
    """Turns about z by each of these."""
    c, s, o = np.cos(a), np.sin(a), 0 * np.asarray(a)
    return np.stack([np.stack([c, -s, o], -1), np.stack([s, c, o], -1), np.stack([o, o, o + 1], -1)], -2)


def _slope(v, t):
    return np.gradient(v, t, axis=0) if len(t) > 1 else 0 * v


class Way:
    """As `walking.Way`: `times`, and the `rows` of the figure's place and of what moves on it, by their names in `Figure.said`. `points`: the places that what goes along the way
    (`guide`) goes through, in its own space as it stands at the start, from where it is on; a height that nobody said is no number, and is the ground's. `how`: its ways of going, one after the other. `was`: how its wheels and chains
    are turned by then. `back`: the way that it goes back along (`walking.Backward`), if that is no straight one."""

    def __init__(self, F, points, by: float | None, how: list, *, ends=None, ground=None, was: dict | None = None, air: bool = False, lands: bool = True, back=None, seed: int = 0):
        from .walking import NARROWS, Path, _blurred, _under, _wrapped, driven

        self.F, self.goes, self.was, self.rows = F, says(F, air), was or {}, {}
        self.takes, self.lands, self.never = self.goes["flies"] if air and takes_off(F) else None, lands, never_lands(F)
        how_ = wingbeats.strokes(F, self.goes) if self.takes or self.goes.get("flies") is True else None
        #: How it uses its wings, of one whose card says so.
        self.wings = None if how_ is None or by is not None and by < 0 else wingbeats.Flight(F, self.goes, how_, (F.seed, seed))
        if self.takes:  # a backward flight beats evenly; measure the same stroke it will use
            self.clearance = stroke(F, even=self.wings is None)
        #: How it goes at so much of its way, from 0 to 1, and the mean of that.
        self.manner, self.how = lambda x: over(how, np.asarray(x, float)), blend([(h, 1 / len(how)) for h in how])
        self.low, self.tall, self.front = size_of(F)
        goes, self.legs = self.goes, _legs(F)
        size = np.mean([long for _, long in self.legs.values()]) if self.legs else .5 * self.tall
        self.fast = float(goes.get("pace", .45 * math.sqrt(GRAVITY * size)))
        self.pace = self.fast * self.how.pace
        hops = goes["hops"] if goes["hops"] is not None else {} if len(self.legs) == 1 and not self.takes else None
        flies = bool(goes.get("flies"))
        self.banks = bool(self.takes or (flies and (goes.get("with") or self.wings)))  # flight with a body pose, not just a path in three dimensions
        rolls = bool(goes["rolls"] or goes["follows"] or flies)
        bends, back = back, by is not None and by < 0
        P, lead = np.array(points, float), guide(F, goes)
        self.ground, said = None, np.isfinite(P[:, 2])
        if ground is not None:  # how high it is at a place as it stands there
            level = float(ground(0.0, 0.0))
            if self.takes and abs(level - self.low) > .05 * self.tall:  # it begins on something that lies on the ground
                level = self.low
            self.ground = lambda x, y: float(ground(x, y)) - level
            P[~said, 2] = [self.ground(*p) for p in P[~said, :2]]
        on = [0]  # the places that lie elsewhere on the ground than the one before
        for i in range(1, len(P)):
            on += [i] if np.hypot(*(P[i] - P[on[-1]])[:2]) > 1e-6 else []
        axle, along = self._axle(), None
        if back:
            path = bends or Path([(0, 0), (0, -1.0)])
            long = by
        elif len(on) < 2:
            path, long = Path([(0, 0), (0, -1.0)]), 0.0
        else:
            bend = float(goes.get("bend", self.pace ** 2 / GRAVITY / BANKS if self.banks else max(self._wheelbase() * 1.6, 1.2 * size, sum(self._long(c) for c in goes["follows"]) * .25)))

            def path_to(ends, by=None):
                path = driven(P[on, :2], bend, ends, NARROWS, by) if rolls else Path(P[on, :2])
                return self._woven(path, *map(float, goes["weaves"])) if goes.get("weaves") else path
            path = self._looks(path_to, P[on, :2], bend, axle, ends) if rolls and ends is not None and axle > 1e-6 else path_to(ends)
            long = path.long
        if flies and not back and len(P) > 1:  # its way is as long as it is in the air, up and down too
            far = np.array([path.stations[on.index(max(j for j in on if j <= i))] for i in range(len(P))]) if len(on) > 1 else np.zeros(len(P))
            under = None if self.ground is None else lambda s: np.array([self.ground(*p) for p in path.place(s) + (P[0, :2] if len(on) < 2 else 0)])
            along = self._takes_way(far, P[:, 2], said, under) if self.takes else self._flown(far, P[:, 2] if said[1:].any() else 0 * far)
            long = along.long
        if rolls and not long:
            raise ValueError(f"{F.name} turns as it goes: give the walk a place too, `to=`")
        begins, last = (0.0, float(bends.turn(by))) if bends else (0.0, 0.0) if back or len(on) < 2 else (float(path.turn(0.0)), float(path.turn(path.long)))
        ends = last if ends is None else last + _wrapped(ends - last)
        if hops is not None:
            t, s, up, turn, closed = self._hops(hops, long, begins, last, ends, path)
        else:
            if self.takes:
                each = max((b["seconds"] for b in goes["beats"].values() if "seconds" in b), default=.4) / math.sqrt(self.how.pace)
                self.on = max(READIES[0] * each, READIES[1]), max(SETTLES[0] * each, SETTLES[1]) if lands else 0.0, each
            self._climbs = along
            t, s, closed = self._rolls(long, 0.0 if rolls else abs(begins), 0.0 if rolls else abs(ends - last), self.on[:2] if self.takes else None)
            up = 0 * t
        self.there_ = float(closed) if not self.takes or self.lands else math.inf
        self.now, over_ground = self._at_times(t, s), s if along is None else along(s)[0]
        if hops is None:
            turn = path.turn(over_ground) if bends else path.turn(np.clip(over_ground, 0, None)) if len(on) > 1 else 0 * t
            if not rolls:  # it turns where it stands before it goes, and once it has come
                a, b = self._turns
                turn = np.where(t < a, begins * G._smooth(t / max(a, 1e-9)), turn) + (ends - last) * G._smooth((t - closed + b) / max(b, 1e-9))
            elif len(on) < 2 and along is not None:  # straight up or down, it comes round on the way
                turn = ends * G._smooth(s / long)
        turn = turn - turn[0] * (1 - G._smooth(t / .3))  # a bend's first piece is turned already

        def stands(far, turn):
            """Where it is so far along its way."""
            place = path.place(far) + (P[0, :2] if len(on) < 2 and not back else 0)
            return place + (lead if back else 0) - np.einsum("nij,j->ni", _about(turn)[:, :2, :2], lead) if lead.any() else place
        place = stands(over_ground, turn)
        if axle > 1e-6 and not back:  # what follows a point of the way with its axle behind that
            turn = self._towed(place, axle, turn[0])
        high = 0 * t
        if ground is not None:
            high = lies = np.array([self.ground(*p) for p in place])
            if hops is not None:  # in the air it goes from where it was to where it lands, whatever lies between
                lies = np.r_[0.0, [self.ground(*p) for p in stands(self.falls, np.interp([b for _, b in self.leaps], t, turn))]] if self.leaps else [0.0]
                high = sum(((v - u) * np.clip((t - a) / (b - a), 0, 1) for (a, b), u, v in zip(self.leaps, lies, lies[1:])), 0 * t)
            elif self.legs and not rolls:  # a body on legs goes over an edge before and after it, and begins and ends where the ground is
                near = G._smooth(np.minimum(t, t[-1] - t) / .3)
                exact = np.where(t < t[-1] / 2, high[0], high[-1])
                high = exact + (_blurred(high, .12 * RATE) - exact) * near
        if self.takes:
            high = along(s)[1] if along is not None else high
            self.room = self._room(s, high, along, None if ground is None else lies)
        elif along is not None and said[1:].any():  # its heights are the scene's: the ground is no more than what it keeps off
            high = along(s)[1]
            if ground is not None:
                air = np.array([p[2] - self.ground(*p[:2]) for p in P]) - level + self.low
                near = np.minimum(np.interp(s, along.at, air), .25 * self.tall) + level - self.low
                high = high - _under(-np.maximum(lies + near - high, 0.0), .12 * RATE) * G._smooth(np.minimum(t, t[-1] - t) / .3)
        self.t, self.s, self.turn, self.place = t, s, turn, place
        self.times, self.seconds, self.there = t, float(t[-1]), float(closed)
        self.steps, going = 1, G._smooth(t / .4) * (G._smooth((t[-1] - t) / .4) if lands else 1)
        if self.never:
            going = 0 * t + 1.0
        rows = self.rows
        rows |= {("place", "x"): place[:, 0], ("place", "y"): place[:, 1], ("place", "z"): high + up, ("place", "turn"): turn}
        if self.takes:
            going = self._takes_off(t, s, high)
        elif self.legs:
            self._steps(hops, going, high)
        self._wheels()
        for k, chain in enumerate(goes["follows"]):
            self._follow(chain, high)
        self._leans(going, high)
        if word := goes.get("with"):
            rows["word", word] = going
        if self.wings:
            self._beats_its_wings(high)
        rows |= cycles(F, goes if not self.wings else {**goes, "beats": {w: b for w, b in goes["beats"].items() if w not in wingbeats.WORDS}}, self.now, t, s) if not self.takes else {}
        rows["held", ""] = going
        self.rows = {n: np.broadcast_to(np.asarray(v, float), t.shape) for n, v in rows.items() if n[0] in ("place", "bone") or np.ptp(v) > 1e-9 or abs(v[0]) > 1e-9}
        self.left = {n: float(v[-1]) for n, v in self.rows.items() if n[0] == "bone"}
        self.far = np.array([place[-1, 0], place[-1, 1], (high + up)[-1]]), float(turn[-1])

    def in_time(self, far, times) -> None:
        """Has it be so far along its way, `far`, at the seconds `times`, as one is who goes along with another: what it does by itself goes as fast as that then does. A leap takes as long as it
        takes, and what waits is on the ground."""
        s, t = np.abs(self.s) / max(abs(float(self.s[-1])), 1e-9), self.t
        share, times = np.asarray(far, float) / float(far[-1]), np.asarray(times, float)
        moving = np.flatnonzero((s > 1e-4) & (s < 1 - 1e-4))
        if len(moving) < 4:
            return
        when = lambda x: np.interp(x, share, times)  # noqa: E731
        if getattr(self, "leaps", None):
            goes, comes = [], []
            for a, b in self.leaps:
                middle = float(np.interp((a + b) / 2, t, s))
                if 1e-4 < middle < 1 - 1e-4:
                    goes.append((a, b)), comes.append(float(when(middle)))
            room = np.diff(np.r_[comes[0] - 10.0, comes, comes[-1] + 10.0])
            half = [min((b - a) / 2, .4 * room[i], .4 * room[i + 1]) for i, (a, b) in enumerate(goes)]
            own, then = np.array(goes).reshape(-1), np.array([v for m, h in zip(comes, half) for v in (m - h, m + h)])
        else:
            i, j = moving[0], moving[-1]
            x = np.linspace(s[i], s[j], 65)
            up = np.maximum.accumulate(s[i:j + 1]) + 1e-12 * np.arange(j + 1 - i)
            own, then = np.interp(x, up, t[i:j + 1]), when(x)
            then = np.maximum.accumulate(then) + 1e-9 * np.arange(len(then))
        first = min(float(own[0]), float(then[0]))
        begins, ends = float(then[0]) - first, float(then[-1]) + float(t[-1] - own[-1])
        now = np.linspace(0.0, ends, max(math.ceil(ends * RATE), 2) + 1)
        at = np.interp(now, np.r_[begins, then[then > begins + 1e-6], ends], np.r_[0.0, own[then > begins + 1e-6], t[-1]])
        self.rows = {n: np.interp(at, t, v) for n, v in self.rows.items()}
        self.there = float(np.interp(self.there, np.r_[0.0, own, t[-1]], np.r_[begins, then, ends]))
        self.s, self.t, self.times, self.seconds = np.interp(at, t, self.s), now, now, ends

    # -- how far it has come by when ---------------------------------------------------------------
    def _rolls(self, long, begins, ends, waits=None):
        """An even pace between a start and a stop, with the turns before and after where it makes them on the spot, or what it `waits` there."""
        a, b = waits or (0.0 if x < .02 else .35 + .45 * x for x in (begins, ends))
        self._turns = a, b
        # `gone`: the seconds that its ways of going would take to there without a start and a stop; it goes through these at one a second.
        far, x = abs(long), np.linspace(0, 1, 2001)
        slow = np.broadcast_to(1 / (self.fast * self.manner(x).pace), x.shape)
        if self.wings and not waits and far:
            ahead, high = (np.gradient(v, x * far) for v in self._climbs(x * far)) if self._climbs else (0 * x + 1, 0 * x)
            slow = slow / self.wings.speeds(high / np.maximum(np.hypot(ahead, high), 1e-9))
        gone = far * np.r_[0.0, np.cumsum((slow[1:] + slow[:-1]) / 2 * np.diff(x))]
        starts, stops = (EASES * float(self.manner(v).eases) for v in (0.0, 1.0))
        if waits and not self.lands or self.never:
            stops = 0.0
        if self.never:  # it is on its way as the shot begins
            starts = 0.0
        top = min(1.0, math.sqrt(2 * gone[-1] / max(starts + stops, 1e-9)))
        starts, stops = max(top * starts, 1e-9), max(top * stops, 1e-9)
        whole = gone[-1] / top + (starts + stops) / 2 if far else 0.0
        t = np.linspace(0, a + whole + b, max(math.ceil((a + whole + b) * RATE), 2) + 1)
        u = t - a
        ramp = lambda x: (lambda y: y ** 3 - y ** 4 / 2)(np.clip(x, 0, 1))  # what a smoothstep comes to  # noqa: E731
        q = top * (starts * ramp(u / starts) + np.clip(u - starts, 0, None) - stops * ramp((u - whole + stops) / stops) - np.clip(u - whole, 0, None))
        return t, long * np.interp(q, gone, x) if far else 0 * t, a + whole + b if b and not waits else a + whole

    def _at_times(self, t, s) -> Travel:
        """How it goes at each of these moments."""
        gone = np.r_[0.0, np.cumsum(np.abs(np.diff(s)))]
        x = gone / gone[-1] if gone[-1] > 1e-9 else t / t[-1]
        return Travel(*(np.broadcast_to(np.asarray(v, float), t.shape) for v in dataclasses.astuple(self.manner(x))))

    @staticmethod
    def _flown(over_ground, high, at=None):
        """A way through the air that goes through places so far along the ground and so high: a function from how far along it one is to both, `long` its length. Where it goes
        straight up or down it stays over its place, so that it halts for a moment where that begins and ends."""
        at = np.r_[0.0, np.cumsum(np.hypot(np.diff(over_ground), np.diff(high)))] if at is None else at
        # Beyond its ends the ground goes on by as it did, and it is level, but for what goes straight up or down.
        long, more = [at[1] - at[0], at[-1] - at[-2]], lambda y, level: [y[0] - level(y[1] - y[0], at[1] - at[0]), *y, y[-1] + level(y[-1] - y[-2], at[-1] - at[-2])]  # noqa: E731
        X_, Y_, Z_ = np.r_[-long[0], at, at[-1] + long[1]], more(over_ground, lambda d, _: d), more(high, lambda d, long: d * abs(d / long) ** 3)

        def along(s):
            return G._through(X_, Y_, s), G._through(X_, Z_, s)
        along.long, along.at = float(at[-1]), at
        return along

    def _takes_way(self, over_ground, high, said, under=None):
        """The same of one that takes off and lands: up from what it stands on until its wings have room, higher the further it goes, by the heights that were `said` for places
        on its way, and down to where it lands. A place that is said no higher than it needs over the ground is flown over. `under`: how high it would stand so far along the ground;
        else that is known where it begins and lands alone. `leap` and `lands`: how far along it has room, and until where."""
        from .walking import _under

        need, body, _ = self.clearance
        self.clear = clear = max(max(np.interp(1.1 * self.how.much, BEATEN, need[:, NOSES.index(0.0)]), body) + OVER * self.tall, LEAST * self.tall)
        z, said, last = np.array(high, float), said.copy(), len(high) - 1
        level = min(z[0], z[last]) if self.lands else z[0]
        for i in range(1, last + (not self.lands)):
            low = level if under is None else float(under(over_ground[[i]])[0])
            said[i] &= not (z[i] < low + clear and (under is not None or z[i] > level - .05 * self.tall))
        said[0], said[last] = True, said[last] or self.lands
        there = np.nonzero(said)[0]
        at = np.r_[0.0, np.cumsum(np.hypot(np.diff(over_ground), np.diff(np.interp(np.arange(last + 1), there, z[there]))))]
        long = float(at[-1])
        if not long:
            return self._flown(over_ground, 0 * z)
        a, b = clear / LEAPS, clear / DROPS if self.lands else 0.0
        if len(there) > 2 or len(there) == 2 and not self.lands:
            a, b = min(a, .5 * float(at[there[1]])), min(b, .5 * float(long - at[there[-2]]))
            ups, downs = [(a, z[0] + clear)], [(long - b, z[last] + clear)] if self.lands else []
            knots = [(0.0, z[0]), *ups, *((at[i], z[i]) for i in there[1:len(there) - self.lands]), *downs]
        else:
            ends = [z[0], z[last]] if self.lands else [z[0]]
            top = max(level + clear + MORE[1] * self.tall * (1 - math.exp(-MORE[0] * over_ground[-1] / (MORE[1] * self.tall))), max(ends) + clear)
            ups, downs = [(a, z[0] + clear), (a + (top - z[0] - clear) / CLIMBS, top)], [(b + (top - z[last] - clear) / GLIDES, top), (b, z[last] + clear)] if self.lands else [(0.0, top)]
            fits = min(1.0, long / (ups[-1][0] + downs[0][0]))
            a, b = a * fits, b * fits
            knots = [(0.0, z[0]), *((u * fits, h) for u, h in ups), *((long - u * fits, h) for u, h in downs)]
        knots.append((long, z[last] if self.lands else knots[-1][1]))
        knots = [k for i, k in enumerate(knots) if not i or k[0] > knots[i - 1][0] + 1e-9 * long]
        X_, Z_ = np.array(knots).T
        # It leaves the ground, and comes to it, steeper than it goes between.
        X_, Z_ = np.r_[2 * X_[0] - X_[1], X_, 2 * X_[-1] - X_[-2]], np.r_[Z_[0] - 3 * (Z_[1] - Z_[0]), Z_, Z_[-1] + (3 if self.lands else 1) * (Z_[-1] - Z_[-2])]
        u = np.linspace(0, long, 2001)
        on = np.r_[True, np.diff(at) > 1e-9 * long]
        x, h = self._flown(over_ground[on], 0 * at[on], at[on])(u)[0], G._through(X_, Z_, u)
        if under is not None:  # and over what lies between
            few, ends = u[::4], np.minimum(u / max(a, 1e-9), (long - u) / max(b, 1e-9) if self.lands else np.inf)
            lacks = np.interp(u, few, under(x[::4])) + clear * np.clip(ends, 0, 1) - h
            h = h - _under(-np.maximum(lacks, 0.0), min(.4 * self.clearance[2] / long, .08) * len(u)) * G._smooth(ends)
        # So far it has come: never faster than its pace, slower where it goes round a corner, and so slow over a height that it isn't thrown.
        rate = np.maximum(np.hypot(np.gradient(x, u), np.gradient(h, u)), 1.0)
        come = np.r_[0.0, np.cumsum((rate[1:] + rate[:-1]) / 2 * np.diff(u))]
        y, top = np.linspace(0, 1, 50), min(1.0, math.sqrt(come[-1] / (EASES * self.pace)))
        fast = top * self.pace * np.interp(np.minimum(come, come[-1] - come if self.lands else np.inf), top ** 2 * EASES * self.pace * (y ** 3 - y ** 4 / 2), G._smooth(y))
        slow = fast * np.sqrt(np.abs(np.gradient(np.gradient(h, u), u)) / (THROWN * GRAVITY))
        rate = np.maximum(rate, -_under(-slow, min(.25 * clear / long, .08) * len(u)))
        s_ = np.r_[0.0, np.cumsum((rate[1:] + rate[:-1]) / 2 * np.diff(u))]

        def along(s):
            return np.interp(s, s_, x), np.interp(s, s_, h)
        along.long, along.leap, along.lands, along.level = float(s_[-1]), float(np.interp(a, u, s_)), float(np.interp(long - b, u, s_)), level
        return along

    def _room(self, s, high, along, lies=None):
        """How high it is over what it could touch: the ground, and near where it takes off and lands what it stands on there."""
        if along is None or not hasattr(along, "leap"):
            return high - (0.0 if lies is None else lies)
        reach = 2 * self.clearance[2]
        room = np.maximum(high - along.level, self.clear) if lies is None else high - lies
        room = np.minimum(room, high - high[0] + 2 * reach * G._smooth((s - along.leap) / reach))
        return np.minimum(room, high - high[-1] + 2 * reach * G._smooth((along.lands - s) / reach)) if self.lands else room

    def _hops(self, hops, long, begins, last, ends, path):
        """Leap after leap: it crouches, flies as long as its height takes and lands; it moves in the air alone, and turns there."""
        each, high = float(hops.get("each", .5 * self.tall)), float(hops.get("high", .25 * self.tall))
        n0, n1 = (0 if abs(x) < .5 else math.ceil(abs(x) / 1.3) for x in (begins, ends - last))
        n = max(round(abs(long) / (each * self.how.each)), 1) if long else 0
        n1 = max(n1, 1) if not n and not n0 and abs(ends - last) > .02 else n1
        whole = n0 + n + n1
        # How it goes in each: those on the spot are as the first on the way, or as the last.
        how = self.manner(np.clip((np.arange(whole) - n0 + .5) / n, 0, 1) if n else (np.arange(whole) + .5) / max(whole, 1))
        each, high, pace = (np.broadcast_to(np.asarray(v, float), whole) for v in (how.each, high * how.high, how.pace))
        fly, down, land = 2 * np.sqrt(2 * high / GRAVITY) / pace ** .5, CROUCHES / pace, LANDS / pace
        falls = np.r_[np.zeros(n0), np.cumsum(each[n0:n0 + n]) / max(each[n0:n0 + n].sum(), 1e-9) * long, np.full(n1, long)]
        turns = np.r_[begins * np.arange(1, n0 + 1) / max(n0, 1), [float(path.turn(f)) if long > 0 or type(path).__name__ == "Backward" else 0.0 for f in falls[n0:n0 + n]], last + (ends - last) * np.arange(1, n1 + 1) / max(n1, 1)]
        if not n1 and len(turns):
            turns[-1] = ends
        # Between two leaps it lands and crouches at once: what it gives as it lands is the crouch of the next.
        lands = np.cumsum(fly + down)
        leaves = lands - fly
        end = lands[-1] + land[-1] * 2.5 if whole else 2.5 * LANDS
        t = np.linspace(0, end, max(math.ceil(end * RATE), 2) + 1)
        s, up, turn, was, round_ = 0 * t, 0 * t, 0 * t, 0.0, 0.0
        for a, b, f, r, h in zip(leaves, lands, falls, turns, high):
            u = np.clip((t - a) / (b - a), 0, 1)
            s, up, turn = s + (f - was) * u, up + 4 * h * u * (1 - u), turn + (r - round_) * G._smooth(u)
            was, round_ = f, r
        self.leaps, self.falls = list(zip(leaves, lands)), falls
        at, v = [0.0], [0.0]
        for i, (a, b) in enumerate(self.leaps):
            at += [a - .3 * down[0] if not i else (self.leaps[i - 1][1] + a) / 2, a + .12 * fly[i], a + .55 * fly[i], b - .02 * fly[i]]
            v += [1.0, -STRETCH, .1, 0.0]
        if self.leaps:
            at += [self.leaps[-1][1] + .55 * land[-1], end]
            v += [GIVES, 0.0]
        self.crouch = G._through(at, v, t) if len(at) > 1 else 0 * t
        if "with" in hops:
            self.rows["word", hops["with"]] = self.crouch * float(hops.get("much", 1.0)) * self._at_times(t, s).high ** .5
        return t, s, up, turn, float(lands[-1]) if len(lands) else end

    @staticmethod
    def _woven(path, wide, each):
        from .walking import Path, _ahead

        s = np.linspace(0, path.long, max(int(path.long / each * 60), 60) + 1)
        aside = _ahead(path.turn(s))[:, ::-1] * (-1, 1)
        off = wide * np.sin(2 * np.pi * s / each) * G._smooth(s / each) * G._smooth((path.long - s) / (.5 * each))
        out = Path(at := path.place(s) + off[:, None] * aside, dense=True)
        if path.stations is not None:
            out.stations = np.interp(path.stations, s, np.r_[0.0, np.cumsum(np.hypot(*np.diff(at, axis=0).T))])
        return out

    # -- what rolls ---------------------------------------------------------------------------------
    def _at(self, bone):
        return self.F.rig.bones[bone]["rest"][:3, 3]

    def _axle(self) -> float:
        """How far behind its middle the wheels are that don't steer."""
        B, steers = self.F.rig.bones, set(self.goes["steers"])
        fixed = [self._at(b)[1] for b in self.goes["rolls"] if not steers & {b, *_above(b, B)}]
        return float(np.mean(fixed)) if steers and fixed else 0.0

    def _wheelbase(self) -> float:
        ys = [self._at(b)[1] for b in self.goes["rolls"]]
        return float(np.ptp(ys)) if len(ys) > 1 else 0.0

    @staticmethod
    def _towed(place, axle, turn):
        """How far round it is, whose axle never goes to the side; `turn` as it begins."""
        out, turn = np.empty(len(place)), float(turn)
        for i, p in enumerate(place):
            if i:
                d = p - place[i - 1]
                # The axle's place goes on as it looks; so the angle to the way closes by the way over how far behind it is.
                turn += math.atan2(d[0] * math.cos(turn) + d[1] * math.sin(turn), axle + d[0] * math.sin(turn) - d[1] * math.cos(turn))
            out[i] = turn
        return out

    def _looks(self, path_to, points, R, axle, ends):
        """The way at whose end it looks where it is to: its axle comes round after its middle, so the way itself goes round further than that. `path_to`: the way that
        ends turned so, by such bends."""
        from .walking import NARROWS, _bends, _shortest, _widest, _wrapped, driven

        def comes(path):
            return self._towed(path.place(np.linspace(0, path.long, max(int(path.long / axle * 60), 200))), axle, 0.0)[-1]

        def lags(behind, long, bend):
            """How far it is behind the way after a piece of it that goes round by `bend` a metre."""
            step = long / 40
            for _ in range(40):
                a = bend - np.sin(behind) / axle
                behind = behind + step * (bend - np.sin(behind + step / 2 * a) / axle)
            return behind
        before = driven(points[:-1], R) if len(points) > 2 else None
        at, h, to = points[-2], 0.0 if before is None else before.comes_in, points[-1]
        late, widest, ways = 0.0 if before is None else float(_wrapped(h - comes(before))), _widest(at, h, to, R), []
        for r, s, e in ((widest * k, s, e) for k in NARROWS for s in (1, -1) for e in (1, -1)):
            tries = np.linspace(-1.5, 1.5, 121)
            for _ in range(3):  # where it comes round to what it is to be, looked for ever finer
                long, one, a, two = _bends(at, h, to, r, s, ends + tries, e)
                straight = np.where(long < np.inf, long, 0.0) - r * (one + two)
                behind = 2 * np.arctan(np.tan(lags(late, r * one, s / r) / 2) * np.exp(-np.maximum(straight, 0) / axle))
                off = np.where(long < np.inf, tries - lags(behind, r * two, e / r), np.nan)
                through = np.nonzero((off[:-1] <= 0) & (off[1:] >= 0) & (np.diff(off) < .3))[0]
                if not len(through):
                    break
                k = through[np.argmin(long[through])]
                far, tries = tries[k] - off[k] * (tries[k + 1] - tries[k]) / max(off[k + 1] - off[k], 1e-12), np.linspace(tries[k], tries[k + 1], 9)
                found = float(long[k]), r, s, e, float(far)
            if len(through):
                ways.append(found)
        if (best := _shortest(ways)) is not None:
            _, *by, more = best
            for _ in range(4):  # and what weaves, or is cut into straight pieces, comes round a little otherwise
                path = path_to(ends + more, tuple(by))
                if abs(short := float(_wrapped(comes(path) - ends))) < 1e-3:
                    return path
                more -= short
            if abs(short) < .02:
                return path
        path_to(ends)  # it says so itself where that is too near
        raise ValueError(f"{self.F.name} has come to that place before its wheels behind have brought it round to what it is to be `facing`: give it more room, by a place before that, `through=`, "
                         "or a narrower `bend` in its card's [goes]")

    def _moved(self, at):
        """How fast a point that goes with the figure moves over the ground, to its left and ahead, for each of `t`."""
        v, w = _slope(self.place, self.t), _slope(self.turn, self.t)
        c, s = np.cos(self.turn), np.sin(self.turn)
        x, y = c * v[:, 0] + s * v[:, 1] - w * at[1], -s * v[:, 0] + c * v[:, 1] + w * at[0]
        return x, -y

    def _wheels(self):
        B, t, turned = self.F.rig.bones, self.t, {}
        for b in self.goes["steers"]:
            left, ahead = self._moved(self._at(b))
            on = np.hypot(left, ahead) > .02 * max(self.pace, 1e-9)
            back = np.sign(self.s[-1]) or 1.0
            a = np.where(on, np.arctan2(left * back, ahead * back), 0.0)
            if on.any():  # before it moves and after it, as when it did
                i = np.nonzero(on)[0]
                a = np.interp(np.arange(len(t)), i, np.clip(np.unwrap(a[i]), -1.3, 1.3))
            a = a * G._smooth(t / .3) * G._smooth((t[-1] - t) / .3)
            turned[b] = a
            self.rows["bone", f"{b}|z"] = a
        for b, r in self.goes["rolls"].items():
            r = float(r) if r is not None else max(float(self._at(b)[2]) - self.low, 1e-3)
            left, ahead = self._moved(self._at(b))
            a = next((turned[x] for x in (b, *_above(b, B)) if x in turned), 0 * t)
            along = left * np.sin(a) + ahead * np.cos(a)
            far = np.r_[0.0, np.cumsum((along[1:] + along[:-1]) / 2 * np.diff(t))]
            self.rows["bone", f"{b}|x"] = self.was.get(("bone", f"{b}|x"), 0.0) + far / r

    # -- what comes after it along the way -------------------------------------------------------------
    def _long(self, chain):
        return float(np.linalg.norm(np.diff([self._at(b) for b in [*chain, None][:-1]], axis=0), axis=1).sum()) + self._tip(chain)[1]

    def _tip(self, chain):
        """Where the last bone of a chain ends, and how long that is: as far again as the one before it (what hangs from it may be its wheels)."""
        at = self._at(chain[-1])
        way = at - self._at(chain[-2]) if len(chain) > 1 else np.array([0, self.F.rig.bones[chain[-1]]["length"], 0.0])
        return at + way, float(np.linalg.norm(way))

    def _follow(self, chain, high):
        """A chain whose joints each go where the front has gone: every one is on the way that lies behind, as far from the one before it as the bone is long."""
        joints = np.array([*(self._at(b) for b in chain), self._tip(chain)[0]])
        rest, longs = np.diff(joints, axis=0), np.linalg.norm(np.diff(joints, axis=0), axis=1)
        B, n = self.F.rig.bones, len(self.t)
        R = _about(self.turn)
        front = np.concatenate([self.place, high[:, None]], 1) + np.einsum("nij,j->ni", R, joints[0])
        # The way of the front, and before it how the chain lies by now.
        lies, M = [joints[0]], np.eye(3)
        for b, r in zip(chain, rest):
            X = B[b]["rest"][:3, :3]
            e = np.array([self.was.get(("bone", f"{b}|{k}"), 0.0) for k in "xyz"])
            M = M @ X @ T.from_euler(e[None], "XYZ")[0] @ X.T
            lies.append(lies[-1] + M @ r)
        fine = [np.linspace(a, b, 12, endpoint=False) for a, b in zip(lies[::-1], lies[::-1][1:])]
        moved = np.r_[True, np.linalg.norm(np.diff(front, axis=0), axis=1) > 1e-9]
        beyond = lies[-1] + (lies[-1] - lies[-2]) * 3
        way = np.concatenate([np.linspace(beyond, lies[-1], 12, endpoint=False), *fine, front[moved]])
        far = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))]
        count = np.cumsum(moved) - 1 + len(way) - moved.sum()
        on, X = far[count], front  # how far along the front is, and where the joint before is
        at = lambda u: np.stack([np.interp(u, far, way[:, i]) for i in range(3)], 1)  # noqa: E731
        before = R
        for b, r, long in zip(chain, rest, longs):
            lo, hi = np.maximum(on - 2.5 * long, 0.0), on - .3 * long
            for _ in range(28):  # the place on the way that is as far from there as the bone is long
                mid = (lo + hi) / 2
                near = np.linalg.norm(at(mid) - X, axis=1) < long
                lo, hi = np.where(near, lo, mid), np.where(near, mid, hi)
            on = (lo + hi) / 2
            d = T.unit(at(on) - X)
            level = lambda v: (np.arctan2(v[..., 0], -v[..., 1]), np.arctan2(v[..., 2], np.hypot(v[..., 0], v[..., 1])))  # noqa: E731
            (yaw, up), (yaw0, up0) = level(d), level(r)
            tip = up - up0
            nod = np.zeros((n, 3, 3))
            nod[:, 0, 0], nod[:, 1, 1], nod[:, 2, 2], nod[:, 1, 2], nod[:, 2, 1] = 1, np.cos(tip), np.cos(tip), np.sin(tip), -np.sin(tip)
            now = _about(yaw) @ nod @ _about(np.full(n, -yaw0))
            M = B[b]["rest"][:3, :3]
            e = np.unwrap(T.to_euler(M.T @ np.swapaxes(before, 1, 2) @ now @ M, "XYZ"), axis=0)
            for i, k in enumerate("xyz"):
                old = self.was.get(("bone", f"{b}|{k}"), 0.0)
                self.rows["bone", f"{b}|{k}"] = e[:, i] + 2 * np.pi * round((old - float(e[0, i])) / (2 * np.pi))
            before, X = now, X + np.einsum("nij,j->ni", now, r)

    # -- legs that aren't two and two ------------------------------------------------------------------
    def _steps(self, hops, going, high):
        """Its feet: all at once as it hops, else one after another; each stays where it is put down, as high as the ground is there, and the rest of the time is in the air."""
        t, legs = self.t, self.legs
        R = _about(self.turn)
        out = {}
        if hops is not None:
            spans = {n: self.leaps for n in legs}
        else:  # so many steps of each as the way asks, one foot after the other
            size = float(np.mean([long for _, long in legs.values()]))
            shorter = 1 / self.now.each
            on = np.hypot(*np.diff(self.place, axis=0).T) * (shorter[1:] + shorter[:-1]) / 2
            many = max(round(on.sum() / (.55 * size)), math.ceil(abs(self.turn).max() / .7), 1)
            n = len(legs)
            order = sorted(legs, key=lambda k: math.atan2(legs[k][0][0], legs[k][0][1]))
            # By how much of the way is gone, with what it turns on the spot; each cycle has a place for every leg.
            gone = np.cumsum(np.r_[0.0, on * self.how.each + .5 * size * np.abs(np.diff(self.turn))])
            q = gone / max(gone[-1], 1e-9) * (many * n)
            when = lambda x: float(np.interp(x, q, t))  # noqa: E731
            spans = {k: [(when(c * n + i), when(c * n + i + 1)) for c in range(many)] for i, k in enumerate(order)}
        lift, sinks = {n: (.0 if hops is not None else .14 * self.now.high) * long for n, (_, long) in legs.items()}, 0 * t
        for name, (end, _) in legs.items():
            at, yaw, air, level = np.repeat(end[None, :2], len(t), 0), 0 * t, 0 * t, 0 * t
            stood, was, lies = end[:2], 0.0, 0.0
            for i, (a, b) in enumerate(spans[name]):
                if b <= a:
                    continue
                mid = spans[name][i + 1][0] if i + 1 < len(spans[name]) else float(t[-1])
                k = int(np.searchsorted(t, (b + mid) / 2 if hops is None and i + 1 < len(spans[name]) else mid if hops is None else b))
                k = min(k, len(t) - 1)
                put, to = self.place[k] + (R[k, :2, :2] @ end[:2]), float(self.turn[k])
                go, u = t >= a, np.clip((t[t >= a] - a) / (b - a), 0, 1)
                w = u if hops is not None else G._smooth(u)
                at[go] = stood + (put - stood) * w[:, None]
                yaw[go] = was + (to - was) * G._smooth(u)
                air[go] = np.maximum(air[go], (4 * u * (1 - u) * (lift[name] if hops is None else 0 * t)[go]))
                # At last it stands as it does at rest, on level ground.
                ground = 0.0 if self.ground is None else float(high[-1]) if i + 1 == len(spans[name]) else self.ground(*put)
                level[go] = lies + (ground - lies) * w
                stood, was, lies = put, to, ground
            rel = np.einsum("nji,nj->ni", R[:, :2, :2], at - self.place) - end[:2]
            out |= {(name, "x"): rel[:, 0], (name, "y"): rel[:, 1], (name, "z"): air + level - high, (name, "turn"): yaw - self.turn}
            sinks = np.maximum(sinks, high - level)
        self.rows |= out
        if np.ptp(sinks) > 1e-9:  # the body goes down with the foot that stands lowest
            from .walking import _blurred

            sinks = _blurred(sinks, .08 * RATE) * G._smooth(np.minimum(t, t[-1] - t) / .3)
        if hops is not None:
            low = float(np.mean([long for _, long in legs.values()]))
            self.rows["hips", "z"] = -.22 * low * np.maximum(self.crouch, 0) * going ** .25 - sinks
        else:
            self.rows["hips", "z"] = -.05 * float(np.mean([long for _, long in legs.values()])) * going - sinks

    # -- up into the air and down again ---------------------------------------------------------------------
    def _takes_off(self, t, s, high):
        """Of one that walks and flies: it crouches and lifts its wings, goes up on the first stroke with its legs drawn after it, beats as hard as it has to climb and to
        gather speed, glides where it goes down, and rears up and puts its feet down as it lands. Gives how far it is in the air at each moment."""
        F, rows, G_ = self.F, self.rows, G._smooth
        ready, settles, each = self.on
        down = self.there_
        whole = down + settles
        up, on = G_((t - ready) / .45) * G_((down - t) / .5), G_(t / (.7 * ready)) * G_((whole - t) / max(.85 * settles, 1e-9))
        v = np.gradient(high, t) / np.maximum(np.hypot(np.gradient(s, t), .15 * self.pace), 1e-9)
        hard = np.clip(.5 + 1.2 * v + .8 * (1 - G_((t - ready) / (2.2 * each))) + .7 * (1 - G_((down - t) / (2 * each))), .1, 1.1) * self.now.much
        rate = np.broadcast_to(np.asarray(self.now.pace, float) ** .5 * (.8 + .25 * hard), t.shape)
        gone = np.r_[0.0, np.cumsum((rate[1:] + rate[:-1]) / 2 * np.diff(t))]
        gone = np.maximum(gone - np.interp(ready, t, gone), 0.0)
        size = float(np.mean([long for _, long in self.legs.values()])) if self.legs else .5 * self.tall
        crouch = G_(t / (.7 * ready)) * (1 - G_((t - .8 * ready) / (.3 * ready + .1)))
        lands = G_((t - down + .1) / .18) * (1 - G_((t - down - .1) / max(settles - .1, 1e-9)))
        sinks = size * ((SPRINGS if self.wings else .24) * crouch + (.24 if self.wings else .16) * lands)
        self.nod = self._nods(up, high)
        if self.wings:  # neither goes so far that its tail comes to the ground
            noses, tail = _tail(F)
            sinks = np.minimum(sinks, max(tail[0], .24 * size))
            self.nod = np.minimum(self.nod, np.interp(high - sinks + tail[0], tail[0] - tail, noses))
        room = self.room - sinks - NEAR * self.tall
        needs = _needs(self.clearance[0], self.nod)
        deep = np.array([np.interp(r, n, BEATEN) for r, n in zip(room, needs)])
        beat = np.minimum(hard, deep)  # no deeper than there is room under its wings
        self.spare = room - [np.interp(h, BEATEN, n) for h, n in zip(beat, needs)]
        shown = G_((t - .25 * ready) / (.75 * ready)) * G_((down + .4 * settles - t) / max(.4 * settles, 1e-9))
        drawn = G_((t - ready - .05) / .55) * G_((down - t) / .45)
        if self.wings:  # its legs go back once they have pushed it off
            leaves = t[np.argmax(high - high[0] > .5 * PUSHES * size)] if (high - high[0]).max() > .5 * PUSHES * size else ready + .05
            drawn = self._drawn = G_((t - leaves) / .7) * G_((down - t) / REARS)
        rows |= _aloft(F, self.goes, beat, gone, s, up, on, shown, drawn, self.nod * up if self.wings else 0.0, lives=self.wings is not None)
        if self.wings:
            self._springs(t, high, size, leaves, down)
        rows["hips", "z"] = rows.get(("hips", "z"), 0.0) - sinks
        if self.wings:
            self._up, self._deep, self._shown = up, np.maximum(deep, 0.0), shown
        return up

    def _springs(self, t, high, size, leaves, down):
        """Its feet push it off: they stay where they stand until its legs are straight, over their toes at last, and hang from it as it goes, one a little after the other. And they
        come forward for what it lands on."""
        G_, rows, F = G._smooth, self.rows, self.F
        c, s = np.cos(self.turn), np.sin(self.turn)
        x, y = -self.place[:, 0], -self.place[:, 1]  # where it stood, as it sees that now
        off = np.maximum(high - high[0], 0.0) / (PUSHES * size)
        far = np.where(off < .7, off, .7 + .3 * np.tanh((off - .7) / .3)) * PUSHES * size  # as far as its legs go
        back = np.minimum(np.hypot(x, y), .5 * size) / np.maximum(np.hypot(x, y), 1e-9)
        comes = REACHES * size * G_((t - down + REARS) / (.6 * REARS)) * G_((down + .02 - t) / .22) * G_((t - leaves) / .3) if self.lands else 0 * t
        over = TIPS * G_((off - .35) / .6)
        for k, (name, (end, _)) in enumerate(self.legs.items()):
            later = LATER * (k % 2) * G_((.5 * (leaves + down) - t) / .3)
            stays = (1 - G_((t - leaves - later) / .7)) * G_((down - t) / .3)
            toes = F.points[(F.points[:, 2] < end[2] + .02 * self.tall) & (np.linalg.norm(F.points[:, :2] - end[:2], axis=1) < .6 * size)]
            toe = max(float(end[1] - toes[:, 1].min()), 0.0) if len(toes) else 0.0
            its = {k: np.interp(t - later, t, rows.get((name, k), 0 * t)) for k in ("x", "y", "z", "nod")}
            rows[name, "x"] = its["x"] + (c * x + s * y) * back * stays
            rows[name, "y"] = its["y"] + (c * y - s * x) * back * stays - comes
            rows[name, "z"] = its["z"] + (toe * np.sin(over) - far) * stays
            rows[name, "nod"] = its["nod"] - over * stays + .5 * comes / size

    def _beats_its_wings(self, high):
        """What its wings do, and its body, head and tail with them, by its card's `strokes`: on top of how its way has it lie."""
        t, rows, goes = self.t, self.rows, self.goes
        bank = rows.get(("hips", "tilt"), 0 * t)
        if self.takes:
            ready, settles, each = self.on
            its = self.wings.rows(t, self.place, high, self.turn, self.fast, self.now, bank, air=self._up, clear=G._smooth(self.room / (.6 * self.tall)), begins=max(ready - .5 * each, 0.0), ends=self.there_ + .9 * settles if self.lands else None, deep=self._deep, word=self.takes.get("with"))
            opens = self.takes.get("opens")
        else:
            its, opens = self.wings.rows(t, self.place, high, self.turn, self.fast, self.now, bank, word=goes.get("with")), "wings open"
        if self.takes and ("hips", "z") in its:  # its legs hang from what goes up and down
            for n in self.legs:
                rows[n, "z"], rows[n, "y"] = rows[n, "z"] + its["hips", "z"] * self._drawn, rows[n, "y"] + its["hips", "y"] * self._drawn
        for n, v in its.items():
            if n[0] == "word" and self.takes and n[1] in (wingbeats.FLAPS, wingbeats.BENT, wingbeats.DRAWN, wingbeats.TURNED, wingbeats.UNEVEN):
                v = v * self._shown
            rows[n] = rows.get(n, 0.0) + v
        if self.wings.shut.any() and opens in self.F.card.own:
            rows["word", opens] = rows.get(("word", opens), 0.0) - self.wings.shut * (rows["word", opens] if self.takes else 1.0)

    # -- what its body does with it ----------------------------------------------------------------------
    def _nods(self, going, high):
        """How far its breast is up as it flies: with the way, and against it as it comes down."""
        fast, climbs, slow = np.hypot(*_slope(self.place, self.t).T), _slope(high, self.t), .2 * self.pace
        level = G._smooth(2 * fast / np.maximum(np.hypot(fast, climbs), slow))  # and stays level where it goes straight up
        if self.takes and self.wings:  # let down on its wings it doesn't dive
            climbs = np.maximum(climbs, .35 * climbs)
        nod = np.arctan2(climbs, np.maximum(fast, slow)) * level * going * (.6 if self.takes else .7 if self.wings else 1)
        return nod + .4 * G._smooth((self.t - self.there_ + (.6 if not self.wings else REARS)) / (.35 if not self.wings else .5)) * G._smooth((self.there_ + .05 - self.t) / .25) if self.takes else nod

    def _leans(self, going, high):
        from .walking import _blurred

        v = _slope(self.place, self.t)
        fast, w = np.hypot(*v.T), _slope(self.turn, self.t)
        if self.goes.get("flies"):  # into the bend, and up and down with the way
            if self.never and self.wings:  # two flights meet level, without slowing down or folding the wings
                going = G._smooth(np.minimum(self.t, self.t[-1] - self.t) / max(self.wings.each, wingbeats.SHORTEST))
            if self.banks and (self.wings or not self.takes):
                # A path joins straight runs by arcs: the acceleration steps at the joins. A winged
                # body banks into that turn and comes out of it over a stroke, not in a single frame.
                w = _blurred(w, max(.08, .4 * _beat(self.goes)) * RATE)
            tilt, self.rows["hips", "nod"] = -np.arctan2(w * fast, GRAVITY) * going, self.nod if self.takes else self._nods(going, high)
            if self.takes:  # its bend is so wide that it needn't lean further, but where it has no room; and near the ground no wing goes down into that
                most = np.arcsin(np.clip(self.spare / self.clearance[2], 1e-3, math.sin(.8)))
                if self.wings:  # and doesn't fall out of its bend in a moment
                    from .walking import _under

                    most = np.maximum(_under(most, .1 * RATE), 1e-3)
                tilt = most * np.tanh(tilt / most)
            self.rows["hips", "tilt"] = tilt
            if self.banks and "head" in self.F.card.body:  # its head stays level whatever its body does
                self.rows |= {("head", k): -(.9 if self.wings else .7) * self.rows["hips", k] for k in ("nod", "tilt")}
        elif self.goes["rolls"] and "chest" in self.F.card.body:  # what stands on springs over its wheels
            wide = .08 * RATE
            self.rows["chest", "tilt"] = .02 * _blurred(w * fast, wide)
            self.rows["chest", "nod"] = -.02 * _blurred(_slope(np.sign(self.s[-1]) * fast, self.t), wide)


def _above(bone, bones):
    while (bone := bones[bone]["parent"]) is not None:
        yield bone


def cycles(F, goes, how, t, s) -> dict:
    """What goes to and fro for as long as it goes, by the time or by the way: words of its own, and waves along chains."""
    out, there = {}, lambda each: G._smooth(t / (.6 * each)) * G._smooth((t[-1] - t) / (.6 * each))
    rate = np.broadcast_to(np.asarray(how.pace, float) ** .5, t.shape)
    beaten = np.r_[0.0, np.cumsum((rate[1:] + rate[:-1]) / 2 * np.diff(t))]  # the seconds that have gone, more of them where it hurries
    for word, of in goes["beats"].items():
        long = of.get("seconds")
        q = beaten / long if long else np.abs(s) / of["metres"]
        out["word", word] = float(of.get("much", 1.0)) * np.sin(2 * np.pi * (q + float(of.get("after", 0.0)))) * how.much * there(long or .5)
    for of in goes["waves"].values():
        each, much, chain = float(of.get("each", 1.0)), float(of.get("much", .3)), of["bones"]
        for k, b in enumerate(chain):  # more of it at its end
            share = (k + 1) / len(chain)
            at = ("bone", f"{b}|{of.get('turn', 'z')}")
            out[at] = out.get(at, 0.0) + much * how.much * share * np.sin(2 * np.pi * (beaten / each - float(of.get("long", 1.0)) * k / len(chain))) * there(each)
    return out


__all__ = ["TRAVELS", "Travel", "Way", "cycles", "of_its_own", "says", "takes_off"]
