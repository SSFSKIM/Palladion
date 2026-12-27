"""A figure on what moves: a seesaw, a cart, a boat, a horse's back. Nobody says it: who sits on a thing goes with it, and so does who is a part of a group that moves.

What the thing does goes into the body from below. The hips go and tilt with it; what is above them comes after, and rights itself. A thing that sets out leaves the chest behind and
the head behind that, one that stops throws them forward; what comes up under one presses the back together, what falls away lets it rise; legs that reach no ground hang and swing.
Each of these is a point on a spring that follows the seat in the scene (`stage.Figure._ridden`): how far it is behind is all that the body is told, in the figure's own space."""

from __future__ import annotations

from . import turns as T
from .tape import np

#: The springs, how many times a second each swings and how soon it is still: the chest, the head, and legs that hang.
FOLLOW = {"body": (1.25, .38), "head": (.95, .32), "legs": (.85, .16)}
#: How far the chest leans for how far it is left behind, in radians for each length of the trunk, and the head beside that; and how far the hips of who stands go.
LEANS, HEAD, HIPS = 1.5, 1.1, .5
#: How far chest and head bow as the seat comes up by a trunk's length more than they do, and the shoulders rise as it falls away.
PRESSED, NODS, SHRUGS = .75, .95, .6
#: The most of each, in radians.
MOST = .5
#: How much of a tilt under it a body takes back in its chest, and with its head; and a tilt that it no longer rights itself from, in sines.
RIGHTS, UPRIGHT, LIES = .5, .4, .7
#: Of legs that hang: how far below the hip the knees are, in thighs, how much of the shin's length is down, from how far above the ground in shins, over how much, and how far the toes fall, in radians.
KNEES, SHINS, FROM, OVER, TOES = .10, .97, .28, .30, .38


def soft(v, most):
    return most * np.tanh(v / most)


def in_body(F, values, n: int, sits, walks) -> dict:
    """What chest, head and shoulders do for what a figure is on, more than its pose says; `walks`: how much of a walk there is, which has a body of its own."""
    full = lambda c: np.broadcast_to(np.asarray(values.get(("rides", c), 0.0), float), (n,))  # noqa: E731
    body, head = (np.stack([full((k, i)) for i in range(3)], 1) / F._trunk_long for k in ("body", "head"))
    tilt = np.stack([full(("up", i)) for i in range(2)], 1)
    rights = 1.0 / (1.0 + ((tilt * tilt).sum(1) / LIES ** 2) ** 2)
    out, still = {}, 1.0 - .6 * walks
    # Forward is -y: to lean there is to nod down, and to its left to tilt that way.
    leans = [soft(LEANS * body[:, k], MOST) * still for k in (0, 1)]
    behind = [soft(HEAD * head[:, k], MOST) * still for k in (0, 1)]
    out["chest", "nod"] = leans[1] + RIGHTS * rights * tilt[:, 1] + soft(PRESSED * body[:, 2], MOST) * still
    out["chest", "tilt"] = -leans[0] - RIGHTS * rights * tilt[:, 0]
    out["head", "nod"] = behind[1] - .6 * leans[1] + UPRIGHT * rights * tilt[:, 1] + soft(NODS * head[:, 2], MOST) * still
    out["head", "tilt"] = -(behind[0] - .6 * leans[0]) - UPRIGHT * rights * tilt[:, 0]
    up = soft(SHRUGS * body[:, 2], MOST) * still
    for side in ("left", "right") if "shoulder" in F.card.body else ():
        out[f"{side} shoulder", "up"] = .5 * (up + np.sqrt(up * up + 1e-6)) - .0005
    stands = (1.0 - (np.clip(sits, 0.0, 1.0) if sits is not None else 0.0)) * (1.0 - walks) if "foot" in F.card.body else 0.0
    for k, i, x in (("x", 0, 1.0), ("y", 1, -1.0)):
        out["hips", k] = x * HIPS * stands * soft(body[:, i], .12) * F._trunk_long
    return out


def with_seat(R, sits, n: int) -> tuple:
    """How the hips are turned with a seat that has turned so since one sat down on it, and how the chest and the head take back what of that is a tilt: `(the turn, {control: more})`."""
    up = R[:, :, 2]
    level = T.unit(np.stack([R[:, 0, 0] + R[:, 1, 1], R[:, 1, 0] - R[:, 0, 1], 0.0 * up[:, 0]], 1))
    x, y = (up[:, 0] * level[:, 0] + up[:, 1] * level[:, 1]), (up[:, 1] * level[:, 0] - up[:, 0] * level[:, 1])  # which way it is tilted, from how the hips look
    rights = 1.0 / (1.0 + ((x * x + y * y) / LIES ** 2) ** 2)
    much = np.clip(sits, 0.0, 1.0)
    turn = np.eye(3) + much[:, None, None] * (R - np.eye(3))
    fore, z = T.unit(turn[:, :, 1]), turn[:, :, 2]
    left = T.unit(np.cross(fore, z))
    more = {("chest", "nod"): -RIGHTS * rights * y, ("chest", "tilt"): RIGHTS * rights * x, ("head", "nod"): -UPRIGHT * rights * y, ("head", "tilt"): UPRIGHT * rights * x}
    return np.stack([left, fore, np.cross(left, fore)], -1), {c: much * v for c, v in more.items()}


def hangs(F, side: str, S, p, sits, swings) -> tuple:
    """Where the foot is of a leg that reaches no ground as one sits, for one that is put at `p`, and how far its toes fall."""
    c, B = F.card, F.rig.bones
    long, shin, _ = F._thigh(side)
    hip = S.matrix(c.side(c.body["leg"], side))[:, :3, 3]
    H = S.matrix(c.body["hips"])[:, :3, :3] @ B[c.body["hips"]]["rest"][:3, :3].T
    x = 1.0 if side == "left" else -1.0
    knee = hip + long * (H @ np.array([.06 * x, -.99, -KNEES]))
    foot = knee + np.array([0.0, 0.0, -SHINS * shin]) + (1.0 + .06 * x) * swings
    high = np.clip(((foot[:, 2] - p[:, 2]) / shin - FROM) / OVER, 0.0, 1.0)
    much = np.clip(2 * sits - 1, 0.0, 1.0) * high * high * (3 - 2 * high)
    return p + much[:, None] * (foot - p), much
