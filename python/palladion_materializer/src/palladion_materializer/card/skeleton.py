"""What a skeleton is, for the model that says one token after another: a person's bones, and what an animal's may be."""

from __future__ import annotations

import numpy as np

NEAR = 2  # cells of 256 along the longest side: two bones aren't nearer than that
MOST_BONES = 150
SIDES = ("left", "right")
FINGERS = ("Thumb", "Index", "Middle", "Ring", "Little")


def tree(fingers: bool) -> list[tuple[str, str | None]]:
    """A person's bones, by VRM's names, each with what it hangs from: in the order in which the model says the bones of
    rigged people by itself, so that laying them down leaves it only the places to find."""
    out: list[tuple[str, str | None]] = []

    def chain(up, *names):
        for n in names:
            out.append((n, up))
            up = n

    chain(None, "hips", "spine", "chest", "upperChest", "neck", "head")
    for s in SIDES:
        chain("upperChest", *(s + n for n in ("Shoulder", "UpperArm", "LowerArm", "Hand")))
        for f in FINGERS if fingers else ():
            chain(s + "Hand", *(s + f + n for n in (("Metacarpal", "Proximal", "Distal") if f == "Thumb" else ("Proximal", "Intermediate", "Distal"))))
    for s in SIDES:
        chain("hips", *(s + n for n in ("UpperLeg", "LowerLeg", "Foot", "Toes")))
    return out


class Script:
    """Which tokens may come next. A person's skeleton is known but for the places. An animal's is the model's to say, within
    what a skeleton is: a bone hangs from one that is there, and doesn't stand where another does."""

    def __init__(self, tokenizer, person, fingers, hangs):
        self.t, self.free = tokenizer, not person or hangs
        self.places = list(range(tokenizer.num_discrete))
        self.plan, self.names, self.parents = [], [], []
        # Each entry: a token that is laid down, "place" (free), or ("of", joint, axis): the place of an earlier one again.
        for name, above in tree(fingers) if person else ():
            up = self.names.index(above) if above else -1
            if above and up != len(self.names) - 1:
                self.plan += [tokenizer.token_id_branch] + [("of", up, c) for c in range(3)]
            self.names.append(name)
            self.parents.append(up)
            self.plan += [("place", len(self.names) - 1, c) for c in range(3)]
        self.where = {(e[1], e[2]): i for i, e in enumerate(self.plan) if isinstance(e, tuple) and e[0] == "place"}

    def next(self, said):
        """`said`: the tokens after the class."""
        n = len(said)
        if n < len(self.plan):
            e = self.plan[n]
            if not isinstance(e, tuple):
                return [e]
            return self.places if e[0] == "place" else [int(said[self.where[e[1], e[2]]])]
        return self.any(said) if self.free else [self.t.eos]

    def any(self, said):
        joints, i = [], 0
        while i < len(said):
            if said[i] == self.t.token_id_branch:
                above = said[i + 1:i + 4]
                if len(above) < 3:
                    return sorted({j[len(above)] for j in joints if j[:len(above)] == tuple(above)})
                i += 4
            here = said[i:i + 3]
            if len(here) < 2:
                return self.places
            if len(here) < 3:
                near = {z + d for x, y, z in joints if abs(x - here[0]) < NEAR and abs(y - here[1]) < NEAR for d in range(1 - NEAR, NEAR)}
                return [z for z in self.places if z not in near]
            joints.append(tuple(here))
            i += 3
        return ([] if len(joints) >= MOST_BONES else [*self.places, self.t.token_id_branch] if joints else self.places) + [self.t.eos] * bool(joints)


def fingers_in_order(names: list[str], joints: np.ndarray) -> list[int]:
    """Which bone each name takes, once the four fingers of a hand are counted from the thumb's side: the model finds the
    fingers, and now and then says them in another order."""
    order = list(range(len(names)))
    for s in SIDES:
        rows = [[names.index(s + f + n) for n in ("Proximal", "Intermediate", "Distal")] for f in FINGERS[1:]]
        bases = joints[[r[0] for r in rows]]
        across = np.linalg.svd(bases - bases.mean(0))[2][0]
        across = across * np.sign(across @ (joints[names.index(s + "ThumbDistal")] - bases.mean(0)) or 1)
        for row, k in zip(rows, np.argsort(-(bases @ across), kind="stable")):
            for i, j in zip(row, rows[k]):
                order[i] = j
    return order


def headings(points: np.ndarray) -> list[float]:
    """How far to turn an animal about up, in radians, before it is asked for: not at all, and so that its length lies
    along y, either end first. The model finds far more in one that faces -y."""
    flat = points[:, :2] - points[:, :2].mean(0)
    x, y = np.linalg.svd(flat[:: max(1, len(flat) // 20_000)], full_matrices=False)[2][0]
    turn = -np.pi / 2 - np.arctan2(y, x)
    out = [0.0]
    for angle in (turn, turn + np.pi):
        angle = float((angle + np.pi) % (2 * np.pi) - np.pi)
        if abs(angle) > np.radians(10):
            out.append(angle)
    return out
