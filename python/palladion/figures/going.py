"""How a figure gets along that has no legs in pairs: on wheels, as a snake or a train, in hops, through the air, on one leg or three. Its card says it, `[goes]`:

    rolls = ["wheel left", "wheel right"]       # each turns about its own x as the ground goes by under it; its size is its height above the ground, or `{ "wheel left" = .3 }`
    steers = ["fork"]                           # turns about its own z to where the way takes it
    follows = [["car 1", "car 2"]]              # chains, from the front backward, that lie along the way that it has come
    weaves = [.12, .7]                          # the way winds to both sides by the first, once in every so many metres
    hops = { each = .3, high = .1, with = "crouches" }     # what it is before a leap and after it, a word of [own]
    flies = true                                # its way goes through the air, and it leans into its bends
    beats = { flaps = .4 }                      # a word of [own] that goes to and fro, once in so many seconds; { metres = .2 } by the way
    waves = { tail = { bones = ["t1", "t2"], turn = "z", much = .4, each = .8, long = 1.0 } }    # goes along a chain
    pace = 1.5                                  # metres a second

`beats` and `waves` are for those on pairs of legs too. All of it is worked out from one thing, how the figure is moved over the ground, in numpy as one table, as a walk's
steps are (`walking.Way`); so a wheel neither slips nor lags behind, whatever the way."""

from __future__ import annotations

import dataclasses
import math
from collections.abc import Mapping

import numpy as np

from palladion.rig import walk as G

from . import turns as T

RATE, GRAVITY = 120, 9.81
#: Seconds in which it comes to its pace and to a stand, and the seconds that a hop crouches and lands.
EASES, CROUCHES, LANDS = .7, .22, .16
#: How far a word of a hop goes beyond none as it leaves the ground, and how much of it is there as it lands.
STRETCH, GIVES = .45, .8
KINDS = ("rolls", "steers", "follows", "weaves", "hops", "flies", "beats", "waves", "pace", "bend")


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


def says(F) -> dict:
    """Its card's `[goes]`, looked through."""
    goes, bones = dict(F.card.data.get("goes", {})), F.rig.bones
    if odd := sorted(set(goes) - set(KINDS)):
        raise KeyError(f"the card's [goes] says {odd[0]!r}: it has {', '.join(KINDS)}")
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
    for w in [*goes["beats"], *([goes["hops"]["with"]] if goes["hops"] and "with" in goes["hops"] else [])]:
        if w not in F.card.own:
            raise KeyError(f"the card's [goes] speaks of {w!r}, which is no word of its [own]: there are {', '.join(F.card.own) or 'none'}")
    for name, b in goes["beats"].items():
        if set(b) not in ({"seconds"}, {"metres"}):
            raise ValueError(f"the card's [goes]: {name!r} beats once in so many `seconds`, or `metres`")
    return goes


def of_its_own(F) -> bool:
    """Whether it goes some other way than on pairs of legs."""
    goes = says(F)
    if any(goes.get(k) for k in ("rolls", "follows", "hops", "flies")):
        return True
    legs = _legs(F)
    by: dict = {}
    for name in legs:
        by.setdefault(name.removeprefix("left").removeprefix("right"), []).append(name)
    return bool(legs) and any(len(two) != 2 for two in by.values())


def _legs(F) -> dict:
    """What it stands on, however many, by name: where the end of each is at rest, and how long the leg is."""
    out = {leg.name: (leg.end, leg.long) for leg in F.legs}
    return out | {n: (np.asarray(c.end, float), c.long) for n, c in F.chains.items() if c.limb.stands}


def size_of(F) -> tuple[float, float, float]:
    """How high its lowest point is at rest, how tall it is, and how far before its middle it goes."""
    P = [m.points for n, m in F.file.skins.meshes.items() if n not in F.card.hidden] or [np.array([b["rest"][:3, 3] for b in F.rig.bones.values()])]
    P = np.concatenate(P)
    return float(P[:, 2].min()), float(np.ptp(P[:, 2])), max(-float(P[:, 1].min()), 0.0)


def _about(a):
    """Turns about z by each of these."""
    c, s, o = np.cos(a), np.sin(a), 0 * np.asarray(a)
    return np.stack([np.stack([c, -s, o], -1), np.stack([s, c, o], -1), np.stack([o, o, o + 1], -1)], -2)


def _slope(v, t):
    return np.gradient(v, t, axis=0) if len(t) > 1 else 0 * v


class Way:
    """As `walking.Way`: `times`, and the `rows` of the figure's place and of what moves on it, by their names in `Figure.said`. `points`: the places that it goes through, in its
    own space as it stands at the start; `was`: how its wheels and chains are turned by then."""

    def __init__(self, F, points, by: float | None, how: Travel, *, ends=None, ground=None, was: dict | None = None):
        from .walking import Path, _wrapped, driven

        self.F, self.goes, self.how, self.was, self.rows = F, says(F), how, was or {}, {}
        self.low, self.tall, self.front = size_of(F)
        goes, self.legs = self.goes, _legs(F)
        size = np.mean([long for _, long in self.legs.values()]) if self.legs else .5 * self.tall
        self.pace = float(goes.get("pace", .45 * math.sqrt(GRAVITY * size))) * how.pace
        hops = goes["hops"] if goes["hops"] is not None else {} if len(self.legs) == 1 else None
        rolls = bool(goes["rolls"] or goes["follows"] or goes.get("flies"))
        back = by is not None and by < 0
        P = np.array(points, float)
        #: What of it goes along the way: its middle, or the front of what follows.
        guide = self._at(goes["follows"][0][0])[:2] * (0, 1) if goes["follows"] else np.zeros(2)
        P[0, :2] = guide
        if back:
            path = Path([(0, 0), (0, -1.0)])
            long = by
        elif len(P) < 2:
            path, long = Path([(0, 0), (0, -1.0)]), 0.0
        else:
            bend = float(goes.get("bend", max(self._wheelbase() * 1.6, 1.2 * size, sum(self._long(c) for c in goes["follows"]) * .25)))
            path = driven(P[:, :2], bend, ends) if rolls else Path(P[:, :2])
            long = path.long
        if rolls and not long:
            raise ValueError(f"{F.name} turns as it goes: give the walk a place too, `to=`")
        if goes.get("weaves") and not back:
            path = self._woven(path, *map(float, goes["weaves"]))
            long = path.long
        begins, last = (0.0, 0.0) if back or not long else (float(path.turn(0.0)), float(path.turn(long)))
        ends = last if ends is None else last + _wrapped(ends - last)
        if hops is not None:
            t, s, up, turn, closed = self._hops(hops, long, begins, last, ends, path)
        else:
            t, s, closed = self._rolls(long, 0.0 if rolls else abs(begins), 0.0 if rolls else abs(ends - last))
            up = 0 * t
            turn = path.turn(np.clip(s, 0, None)) if long > 0 else 0 * t
            if not rolls:  # it turns where it stands before it goes, and once it has come
                a, b = self._turns
                turn = np.where(t < a, begins * G._smooth(t / max(a, 1e-9)), turn) + (ends - last) * G._smooth((t - closed + b) / max(b, 1e-9))
        turn = turn - turn[0] * (1 - G._smooth(t / .3))  # a bend's first piece is turned already
        place = path.place(s)
        if guide.any():
            place = place + (guide if back else 0) - np.einsum("nij,j->ni", _about(turn)[:, :2, :2], guide)
        if (axle := self._axle()) > 1e-6 and not back:  # what follows a point of the way with its axle behind that
            turn = self._towed(place, axle, turn)
        high = 0 * t
        if ground is not None:
            high = np.array([ground(*p) for p in place]) - ground(0.0, 0.0)
        if goes.get("flies") and P.shape[1] > 2 and long > 0:
            at = [0.0] + [float(path._s[int(np.hypot(*(path._at - p[:2]).T).argmin())]) for p in P[1:-1]] + [path.long]
            at = np.maximum.accumulate(np.array(at) + 1e-9 * np.arange(len(at)))
            high = high + G._through(at, P[:, 2] - P[0, 2], s)
        self.t, self.s, self.turn, self.place = t, s, turn, place
        self.times, self.seconds, self.there = t, float(t[-1]), float(closed)
        self.steps, going = 1, G._smooth(t / .4) * G._smooth((t[-1] - t) / .4)
        rows = self.rows
        rows |= {("place", "x"): place[:, 0], ("place", "y"): place[:, 1], ("place", "z"): high + up, ("place", "turn"): turn}
        if self.legs:
            self._steps(hops, up, going)
        self._wheels()
        for k, chain in enumerate(goes["follows"]):
            self._follow(chain, high)
        self._leans(going, high)
        rows |= cycles(F, goes, how, t, s)
        rows["held", ""] = going
        self.rows = {n: np.broadcast_to(np.asarray(v, float), t.shape) for n, v in rows.items() if n[0] in ("place", "bone") or np.ptp(v) > 1e-9 or abs(v[0]) > 1e-9}
        self.left = {n: float(v[-1]) for n, v in self.rows.items() if n[0] == "bone"}
        self.far = np.array([place[-1, 0], place[-1, 1], (high + up)[-1]]), float(turn[-1])

    # -- how far it has come by when ---------------------------------------------------------------
    def _rolls(self, long, begins, ends):
        """An even pace between a start and a stop, with the turns before and after where it makes them on the spot."""
        a, b = (0.0 if x < .02 else .35 + .45 * x for x in (begins, ends))
        self._turns = a, b
        ease, far, v = EASES * self.how.eases, abs(long), self.pace
        if far < v * ease:
            v = math.sqrt(far * v / ease) if far else 0.0
            ease = far / v if far else 0.0
        whole = far / v + ease if far else 0.0
        t = np.linspace(0, a + whole + b, max(math.ceil((a + whole + b) * RATE), 2) + 1)
        u = t - a
        ramp = lambda x: (lambda y: y ** 3 - y ** 4 / 2)(np.clip(x, 0, 1))  # what a smoothstep comes to  # noqa: E731
        s = v * ease * (ramp(u / max(ease, 1e-9)) - ramp((u - (whole - ease)) / max(ease, 1e-9))) + v * (np.clip(u - ease, 0, None) - np.clip(u - whole, 0, None)) if far else 0 * t
        return t, math.copysign(1, long) * np.minimum(s, far), a + whole + b if b else a + whole

    def _hops(self, hops, long, begins, last, ends, path):
        """Leap after leap: it crouches, flies as long as its height takes and lands; it moves in the air alone, and turns there."""
        each, high = float(hops.get("each", .5 * self.tall)) * self.how.each, float(hops.get("high", .25 * self.tall)) * self.how.high
        n0, n1 = (0 if abs(x) < .5 else math.ceil(abs(x) / 1.3) for x in (begins, ends - last))
        n = max(round(abs(long) / each), 1) if long else 0
        n1 = max(n1, 1) if not n and not n0 and abs(ends - last) > .02 else n1
        fly, down, land = 2 * math.sqrt(2 * high / GRAVITY) / self.how.pace ** .5, CROUCHES / self.how.pace, LANDS / self.how.pace
        falls = np.r_[np.zeros(n0), np.arange(1, n + 1) / max(n, 1) * long, np.full(n1, long)]
        turns = np.r_[begins * np.arange(1, n0 + 1) / max(n0, 1), [float(path.turn(f)) if long > 0 else 0.0 for f in falls[n0:n0 + n]], last + (ends - last) * np.arange(1, n1 + 1) / max(n1, 1)]
        if not n1 and len(turns):
            turns[-1] = ends
        # Between two leaps it lands and crouches at once: what it gives as it lands is the crouch of the next.
        leaves = down + np.arange(len(falls)) * (fly + down)
        lands = leaves + fly
        end = (lands[-1] if len(lands) else 0.0) + land * 2.5
        t = np.linspace(0, end, max(math.ceil(end * RATE), 2) + 1)
        s, up, turn, was, round_ = 0 * t, 0 * t, 0 * t, 0.0, 0.0
        for a, b, f, r in zip(leaves, lands, falls, turns):
            u = np.clip((t - a) / (b - a), 0, 1)
            s, up, turn = s + (f - was) * u, up + 4 * high * u * (1 - u), turn + (r - round_) * G._smooth(u)
            was, round_ = f, r
        self.leaps = list(zip(leaves, lands))
        at, v = [0.0], [0.0]
        for i, (a, b) in enumerate(self.leaps):
            at += [a - .3 * down if not i else (self.leaps[i - 1][1] + a) / 2, a + .12 * fly, a + .55 * fly, b - .02 * fly]
            v += [1.0, -STRETCH, .1, 0.0]
        if self.leaps:
            at += [self.leaps[-1][1] + .55 * land, end]
            v += [GIVES, 0.0]
        self.crouch = G._through(at, v, t) if len(at) > 1 else 0 * t
        if "with" in hops:
            self.rows["word", hops["with"]] = self.crouch * float(hops.get("much", 1.0)) * self.how.high ** .5
        return t, s, up, turn, float(lands[-1]) if len(lands) else end

    @staticmethod
    def _woven(path, wide, each):
        from .walking import Path, _ahead

        s = np.linspace(0, path.long, max(int(path.long / each * 60), 60) + 1)
        aside = _ahead(path.turn(s))[:, ::-1] * (-1, 1)
        off = wide * np.sin(2 * np.pi * s / each) * G._smooth(s / each) * G._smooth((path.long - s) / (.5 * each))
        return Path(path.place(s) + off[:, None] * aside, dense=True)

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

    def _towed(self, place, axle, tangent):
        """How far round it is, whose axle never goes to the side."""
        out, turn = np.empty(len(place)), float(tangent[0])
        for i, p in enumerate(place):
            if i:
                d = p - place[i - 1]
                # The axle's place goes on as it looks; so the angle to the way closes by the way over how far behind it is.
                turn += math.atan2(d[0] * math.cos(turn) + d[1] * math.sin(turn), axle + d[0] * math.sin(turn) - d[1] * math.cos(turn))
            out[i] = turn
        return out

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
        """Where the last bone of a chain ends, and how long that is."""
        B, last = self.F.rig.bones, chain[-1]
        on = [b["rest"][:3, 3] for b in B.values() if b["parent"] == last]
        at = self._at(last)
        way = on[0] - at if on else (at - self._at(chain[-2]) if len(chain) > 1 else np.array([0, B[last]["length"], 0.0]))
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
    def _steps(self, hops, up, going):
        """Its feet: all at once as it hops, else one after another; each stays where it is put down, and the rest of the time is in the air."""
        t, legs = self.t, self.legs
        R = _about(self.turn)
        out = {}
        if hops is not None:
            spans = {n: self.leaps for n in legs}
        else:  # so many steps of each as the way asks, one foot after the other
            size = float(np.mean([long for _, long in legs.values()]))
            many = max(round(abs(float(self.s[-1])) / (.55 * size * self.how.each)), math.ceil(abs(self.turn).max() / .7), 1)
            n = len(legs)
            order = sorted(legs, key=lambda k: math.atan2(legs[k][0][0], legs[k][0][1]))
            # By how much of the way is gone, with what it turns on the spot; each cycle has a place for every leg.
            gone = np.cumsum(np.r_[0.0, np.hypot(*np.diff(self.place, axis=0).T) + .5 * size * np.abs(np.diff(self.turn))])
            q = gone / max(gone[-1], 1e-9) * (many * n)
            when = lambda x: float(np.interp(x, q, t))  # noqa: E731
            spans = {k: [(when(c * n + i), when(c * n + i + 1)) for c in range(many)] for i, k in enumerate(order)}
        lift = {n: (.0 if hops is not None else .14 * self.how.high) * long for n, (_, long) in legs.items()}
        for name, (end, _) in legs.items():
            at, yaw, air = np.repeat(end[None, :2], len(t), 0), 0 * t, 0 * t
            stood, was = end[:2], 0.0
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
                air[go] = np.maximum(air[go], 4 * u * (1 - u) * lift[name])
                stood, was = put, to
            rel = np.einsum("nji,nj->ni", R[:, :2, :2], at - self.place) - end[:2]
            out |= {(name, "x"): rel[:, 0], (name, "y"): rel[:, 1], (name, "z"): air, (name, "turn"): yaw - self.turn}
        self.rows |= out
        if hops is not None:
            low = float(np.mean([long for _, long in legs.values()]))
            self.rows["hips", "z"] = -.22 * low * np.maximum(self.crouch, 0) * going ** .25
        else:
            self.rows["hips", "z"] = -.05 * float(np.mean([long for _, long in legs.values()])) * going

    # -- what its body does with it ----------------------------------------------------------------------
    def _leans(self, going, high):
        v = _slope(self.place, self.t)
        fast, w = np.hypot(*v.T), _slope(self.turn, self.t)
        if self.goes.get("flies"):  # into the bend, and up and down with the way
            self.rows["hips", "tilt"] = -np.arctan2(w * fast, GRAVITY) * going
            self.rows["hips", "nod"] = -np.arctan2(_slope(high, self.t), np.maximum(fast, .2 * self.pace)) * going
        elif self.goes["rolls"] and "chest" in self.F.card.body:  # what stands on springs over its wheels
            from .walking import _blurred

            wide = .08 * RATE
            self.rows["chest", "tilt"] = .02 * _blurred(w * fast, wide)
            self.rows["chest", "nod"] = -.02 * _blurred(_slope(np.sign(self.s[-1]) * fast, self.t), wide)


def _above(bone, bones):
    while (bone := bones[bone]["parent"]) is not None:
        yield bone


def cycles(F, goes, how, t, s) -> dict:
    """What goes to and fro for as long as it goes, by the time or by the way: words of its own, and waves along chains."""
    out, there = {}, lambda each: G._smooth(t / (.6 * each)) * G._smooth((t[-1] - t) / (.6 * each))
    for word, of in goes["beats"].items():
        long = of.get("seconds")
        q = t / long * how.pace ** .5 if long else np.abs(s) / of["metres"]
        out["word", word] = np.sin(2 * np.pi * q) * how.much * there(long or .5)
    for of in goes["waves"].values():
        each, much, chain = float(of.get("each", 1.0)), float(of.get("much", .3)), of["bones"]
        for k, b in enumerate(chain):  # more of it at its end
            share = (k + 1) / len(chain)
            at = ("bone", f"{b}|{of.get('turn', 'z')}")
            out[at] = out.get(at, 0.0) + much * how.much * share * np.sin(2 * np.pi * (t / each * how.pace ** .5 - float(of.get("long", 1.0)) * k / len(chain))) * there(each)
    return out


__all__ = ["TRAVELS", "Travel", "Way", "cycles", "of_its_own", "says"]
