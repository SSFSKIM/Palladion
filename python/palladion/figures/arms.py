"""An arm that brings a hand to a place, turned so: how easy it has that, and to which side its elbow goes.

A hand and its elbow are chosen together. A wrist bends to the palm and to the back of the hand, less to a side; the lower arm rolls from palm up to
palm down and no further; the upper arm hangs rather than that it is raised, and goes neither far behind its shoulder nor through the chest to the other one. Between shoulder and wrist the elbow can only go round in a circle, so all places on that are tried, and
an arm keeps out of its own body and face, out of the head of who is beside it, and from between a face and who looks at that, the camera."""

from __future__ import annotations

import os
from dataclasses import dataclass, replace

import numpy as np

#: How far round from its usual side an elbow is tried.
ROUND_TO = np.linspace(-1.5, 1.5, 13)
#: What counts: a wrist that bends past what is easy (to the palm or the back, to a side), by the square; a lower arm rolled past that; an elbow that goes round from its usual side; an upper arm that is raised.
BENT, ASIDE, ROLLED, ROUND, RAISED = 1.5, 3.5, 2.2, .22, 1.3
#: How far each of these is easy, in radians: to a side, toward the thumb and toward the little finger, where a hand goes as it hits with a hammer or pours.
EASY_BENT, EASY_ASIDE, EASY_ROLLED = .25, (.15, .40), .9
#: That an upper arm goes further behind its shoulder than one does: by the square of what it is over a share of its length, one where it is level and as much more as it hangs, and less by how much it goes to the other side.
BEHIND, BEHIND_TO = 6.0, (.45, .40, 1.2)
#: That a lower arm goes across before its own body, by the square of what it is past where one goes with the upper arm at ease: that is turned in as far as it goes then, and nobody hits or stirs from there.
ACROSS, ACROSS_TO = 5.0, .5
#: What a hand's length more than the arm is long costs, one that the arm is in a body, and that it hides a face altogether.
OUT_OF_REACH, IN_WAY, HIDES = 6.0, 2.5, 1.2
#: And by the square, that it is so deep in a body that this shows; and how much thicker it is there than where it hides something.
IN_BODY, FLESH = 12.0, 1.6
#: That an elbow goes round from where it was in the pose before; and that who holds a thing out has the hand on the other's side of it.
FROM_THERE, ON_THEIR_SIDE = .15, .8
#: How thick an arm is, of how long the upper one is.
THICK = .16
#: Spots of an arm: along the upper one from the shoulder, along the lower one from the elbow, and along the hand from the wrist, by hands' lengths.
UPPER, LOWER, HAND = (.55, .8, 1.0), (.3, .6, .9), (.5, 1.1, 1.7)
#: How many balls and lines at most a place has.
BALLS, LINES = 16, 3
#: What `Places` has a row of for each.
OF_EACH = ("shoulder", "out", "up", "long", "dear", "which", "balls", "lines", "toward", "back", "other", "counts")


@dataclass
class Places:
    """Where a hand brings what it has, a row for each place and each way round that the thing may be there: all from the thing's own place there, and turned back as the thing is turned on the way."""

    shoulder: np.ndarray  # n x 3
    out: np.ndarray  # n x 3, the usual way out of the elbow
    up: np.ndarray  # n x 3
    long: np.ndarray  # n x 2, the upper and the lower arm
    dear: np.ndarray  # n, what it costs besides
    which: np.ndarray  # n, which place it is: of several rows of one, the ways round that a thing may be there, one counts
    balls: np.ndarray  # n x BALLS x 4, what the arm keeps out of, and how large
    lines: np.ndarray  # n x LINES x 7, a face, the way from it to the camera, and how large the face is
    toward: np.ndarray  # n x 3, the way to whom it is held out there, or nothing: the hand is on the other side of it
    back: np.ndarray  # n x 3, where the chest has its back; nothing for what has none
    other: np.ndarray  # n, for which place on the thing this is, of several that would do as well wherever it is put, as a round rim's at a mouth: one of them counts, everywhere the same; -1 where it is for all
    counts: np.ndarray  # n, how much what it costs an arm there counts: less where the thing is only taken or put down, which is a moment, than where it is used
    side: float = 1.0  # a left arm's or a right one's, -1; 0 of a limb that has no such elbow

    @classmethod
    def of(cls, rows, side: float) -> "Places | None":
        """From rows `(shoulder, out, up, (upper, lower), dear, which, balls, lines, toward, back)`, `other` where that isn't 0, and `counts` where that isn't 1."""
        if not rows:
            return None
        many = lambda v, n, k: np.concatenate([np.reshape(v, (-1, k))[:n], np.zeros((max(n - len(v), 0), k))])  # noqa: E731
        a, b, c, d, e, f, g, h, i, j, k, m = zip(*((*row, *(0, 1.0)[len(row) - 10:]) for row in rows))
        return cls(*(np.array(v, float) for v in (a, b, c, d, e, f)), np.array([many(v, BALLS, 4) for v in g]), np.array([many(v, LINES, 7) for v in h]), np.array(i, float), np.array(j, float), np.array(k, int), np.array(m, float), side)

    def __len__(self):
        return len(self.which)

    def __getitem__(self, i) -> "Places":
        return replace(self, **{k: getattr(self, k)[i] for k in OF_EACH})

    def turned(self, L) -> "Places":
        """The same for a hand that is another way round, `p @ L`."""
        balls, lines = self.balls.copy(), self.lines.copy()
        balls[..., :3], lines[..., :3], lines[..., 3:6] = balls[..., :3] @ L, lines[..., :3] @ L, lines[..., 3:6] @ L
        return replace(self, shoulder=self.shoulder @ L, out=self.out @ L, up=self.up @ L, toward=self.toward @ L, back=self.back @ L, balls=balls, lines=lines)

    def about(self, p) -> "Places":
        """The same from another place of the thing."""
        balls, lines = self.balls.copy(), self.lines.copy()
        balls[..., :3] -= p
        lines[..., :3] -= p
        return replace(self, shoulder=self.shoulder - p, balls=balls, lines=lines)

    def rounded(self, digits: int = 7) -> "Places":
        return replace(self, **{k: np.round(getattr(self, k), digits) for k in OF_EACH})

    def bytes(self) -> bytes:
        return b"".join(np.ascontiguousarray(getattr(self, k)).tobytes() for k in OF_EACH) + str((self.balls.shape, self.side)).encode()


def ease(places: Places, long: float, at, L, clear: bool = True, some=ROUND_TO, was: float | None = None) -> tuple:
    """What each of some ways of having a thing (its place `at` in the hand, m x 3, and the turn `L`) costs an arm at each of `places`, and how far round the elbow then is: `(m x n, m x n)`. `clear`: whether
    it is to keep out of what is in its way. `was`: how far round it was just before."""
    m, n = len(at), len(places)
    turn = lambda v: np.einsum("nj,mjk->mnk", v, L)  # noqa: E731
    shoulder = turn(places.shoulder) + at[:, None]  # all from the wrist, in the hand's frame
    d = -shoulder
    far = np.linalg.norm(d, axis=-1)
    upper, lower = places.long.T
    if not places.side:  # it comes from its last joint, however far that is
        upper, lower = np.zeros((2, n))
    over, near = np.maximum(far - upper - lower, 0.0) if places.side else 0.0, np.clip(far, abs(upper - lower) * 1.0001 + 1e-6, (upper + lower) * (1 - 1e-6)) if places.side else far
    d = d / np.maximum(far, 1e-9)[..., None]
    way, up = turn(places.out), turn(places.up)
    out = way - (way * d).sum(-1)[..., None] * d
    out = out / np.maximum(np.linalg.norm(out, axis=-1), 1e-6)[..., None]
    lean = np.arccos(np.clip((upper ** 2 + near ** 2 - lower ** 2) / np.maximum(2 * upper * near, 1e-12), -1, 1)) if places.side else 0.0 * near
    by = np.asarray(some, float) if places.side else np.zeros(1)
    to = out[:, :, None] * np.cos(by)[:, None] + np.cross(d, out)[:, :, None] * np.sin(by)[:, None]
    u = d[:, :, None] * np.cos(lean)[..., None, None] + to * np.sin(lean)[..., None, None]  # the way of the upper arm, and of the lower one
    low = d[:, :, None] * near[..., None, None] - u * upper[:, None, None]
    v = low / np.maximum(np.linalg.norm(low, axis=-1), 1e-9)[..., None]
    if places.side:
        aside = places.side * np.arcsin(np.clip(v[..., 1], -1, 1))  # the lower arm's to the thumb's side, so the hand's to the other
        aside = np.maximum(aside - EASY_ASIDE[1], -aside - EASY_ASIDE[0])
        bend = np.arctan2(np.abs(v[..., 2]), v[..., 0])
        h = places.side * np.cross(u, v)  # to the middle of the body: there a palm looks that is neither up nor down
        s = np.linalg.norm(h, axis=-1)
        palm = np.array([0, 0, 1.0]) - v[..., 2:] * v
        roll = np.abs(np.arctan2((np.cross(h, palm) * v).sum(-1), (h * palm).sum(-1)))
        cost = BENT * np.maximum(bend - EASY_BENT, 0.0) ** 2 + ASIDE * np.maximum(aside, 0.0) ** 2 + ROLLED * np.maximum(roll - EASY_ROLLED - .8 * (1 - np.minimum(s, 1.0)), 0.0) ** 2
        behind = turn(places.back)
        across = np.cross(up, behind) * places.side  # to the other side
        level, on, over_ = BEHIND_TO
        far_back = (u * behind[:, :, None]).sum(-1) - level - on * np.maximum(-(u * up[:, :, None]).sum(-1), 0.0) + over_ * np.maximum((u * across[:, :, None]).sum(-1), 0.0)
        cost = cost + BEHIND * np.maximum(far_back, 0.0) ** 2 * (np.abs(places.back).sum(1) > 0)[:, None]
        cost = cost + ACROSS * np.maximum((v * across[:, :, None]).sum(-1) - ACROSS_TO, 0.0) ** 2
        cost = cost + RAISED * np.maximum((u * up[:, :, None]).sum(-1) + .5, 0.0) + ROUND * by * by
    else:
        cost = BENT * np.maximum(np.arccos(np.clip(v[..., 0], -1, 1)) - EASY_BENT, 0.0) ** 2
    if clear:
        elbow = shoulder[:, :, None] + u * upper[:, None, None]
        whole = [shoulder[:, :, None] + k * (elbow - shoulder[:, :, None]) for k in UPPER] if places.side else []
        whole += [elbow + k * (0.0 - elbow) for k in LOWER]
        spots = np.stack([*whole, *(np.broadcast_to(np.array([k * long, 0.0, .1 * long]), elbow.shape) for k in HAND)], 3)  # m x n x by x spots x 3
        thick = np.where(np.arange(spots.shape[3]) < len(whole), .5 * THICK * (upper + lower)[:, None] / 2 if places.side else np.full((n, 1), .3 * long), .15 * long)  # n x spots
        for k in range(places.balls.shape[1]):
            r = places.balls[:, k, 3]
            if not (r > 0).any():
                continue
            c = turn(places.balls[:, k, :3]) + at[:, None]
            deep = (r[:, None, None] + FLESH * thick[:, None]) * (r[:, None, None] > 0) - np.linalg.norm(spots - c[:, :, None, None], axis=-1)
            deep = np.maximum(deep, 0.0).max(-1) / long
            cost = cost + IN_WAY * deep + IN_BODY * deep * deep
        for k in range(places.lines.shape[1]):
            r = places.lines[:, k, 6]
            if not (r > 0).any():
                continue
            c, w = turn(places.lines[:, k, :3]) + at[:, None], turn(places.lines[:, k, 3:6])
            q = spots - c[:, :, None, None]
            along = (q * w[:, :, None, None]).sum(-1)
            off = np.linalg.norm(q - along[..., None] * w[:, :, None, None], axis=-1)
            hidden = np.clip((1.1 * r[:, None, None] + thick[:, None] - off) / np.maximum(r[:, None, None], 1e-9), 0.0, 1.0) * (along > .3 * r[:, None, None]) * (r[:, None, None] > 0)
            cost = cost + HIDES * hidden.max(-1)
    if was is not None:
        cost = cost + FROM_THERE * (by - was) ** 2
    best = cost.argmin(-1)
    middle = np.array([long, 0.0, .3 * long]) - at  # the hand, from the thing
    middle = middle / np.maximum(np.linalg.norm(middle, axis=1, keepdims=True), 1e-9)
    over = OUT_OF_REACH * over / long + ON_THEIR_SIDE * np.maximum(np.einsum("mk,mnk->mn", middle, turn(places.toward)) + .2, 0.0) * (np.abs(places.toward).sum(1) > 0)
    return np.take_along_axis(cost, best[..., None], -1)[..., 0] + over + places.dear, by[best]


def thing_in_way(points, balls, lines, long: float) -> float:
    """What it costs that a thing itself, by some points of its skin, is in what an arm keeps out of (`balls`, k x 4), or before a face (`lines`, k x 7, as `Places` has them)."""
    if not len(points):
        return 0.0
    cost = 0.0
    if len(balls):
        cost += IN_WAY * float(np.maximum(.9 * balls[:, 3] - np.linalg.norm(points[:, None] - balls[None, :, :3], axis=-1), 0.0).max()) / long
    if len(lines):
        q, r = points[:, None] - lines[None, :, :3], np.maximum(lines[:, 6], 1e-9)
        along = (q * lines[:, 3:6]).sum(-1)
        off = np.linalg.norm(q - along[..., None] * lines[:, 3:6], axis=-1)
        cost += HIDES * float((np.clip(1.1 - off / r, 0.0, 1.0) * (along > .3 * r)).max())
    return cost


def cost(places: Places | None, long: float, at, L, clear: bool = True, some=ROUND_TO) -> np.ndarray:
    """What it costs, for rows of places of a thing in the hand and turns of that, that the hand goes on having it so to all the places where it is brought. Who takes a cup to drink from it takes it as it will be held at the mouth.
    What a place costs however the hand has the thing isn't counted: beside it nothing else would be."""
    return np.zeros(len(at)) if places is None or not len(at) else each_cost(places, long, at, L, clear, some).min(0)


def each_cost(places: Places, long: float, at, L, clear: bool = True, some=ROUND_TO) -> np.ndarray:
    """The same for each place on the thing that would do as well (`Places.other`), a row for each."""
    step = max(int(40000 / max(len(places) * len(some), 1)), 1)

    def of(i):
        c, _ = ease(places, long, at[i:i + step], L[i:i + step], clear, some)
        each = np.stack([[places.counts[mine].max() * (c[:, mine & (places.other == k) | mine & (places.other < 0)].min(1) - places.dear[mine].min()) for k in range(max(int(places.other.max()), 0) + 1)] for mine in (places.which == k for k in np.unique(places.which))], 1)
        return .8 * each.max(1) + .2 * each.mean(1)

    parts = range(0, len(at), step)
    if len(parts) < 3:
        return np.concatenate([of(i) for i in parts], 1)
    from concurrent.futures import ThreadPoolExecutor  # it brings `queue`, a name that a script's own module may have

    with ThreadPoolExecutor(min(len(parts), os.cpu_count() or 1, 12)) as pool:
        return np.concatenate(list(pool.map(of, parts)), 1)
