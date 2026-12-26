"""How far a hand closes on a thing: each finger until its skin meets it, and a pinch as wide as what is between its two pads.

A thing is what lies in the ellipsoid, squared off a little, that its size gives; a pose that says itself how the fingers are held is left as it is."""

from __future__ import annotations

import numpy as np

from .words import CURLS, HANDS

FINGERS = CURLS[:-1]
#: How squared off, the steps from flat to a fist in which the way of a finger is tried, how far one closes on what it never meets, and how open a hand comes to a thing.
SQUARE, STEPS, MEETS_NONE, COMES_OPEN = 3.0, 41, .62, .45


def _between(a: str, b: str, by):
    """A hand held between two of its drawings, by an array of how far."""
    rows = {}
    for k in (*FINGERS, "spread"):
        x, y = (np.atleast_1d(np.asarray(HANDS[d][k], float)) for d in (a, b))
        rows[k] = x + by[:, None] * (y - x)
    return rows


def joints(hand, how) -> dict:
    """Where the joints of each finger are and its end, in the figure's space at rest, for the numbers of a held hand."""
    R, out = dict(hand.turns(how)), {}
    for f, bones in hand.bones.items():
        p = [*hand.joints[f][:-1], hand.flesh[f][0]]
        M, at = np.eye(3), np.asarray(p[0], float)
        row = [np.broadcast_to(at, (len(how[f]), 3))]
        for b, u, v in zip(bones, p, p[1:]):
            M = M @ np.asarray(R[b], float)
            at = at + M @ np.asarray(v - u, float)
            row.append(at)
        out[f] = np.stack(row, 1)
    return out


def pinched(hand, half) -> dict:
    """The drawings of a hand that has a thing of half the size `half`, along the hand's own three ways, between thumb and forefinger."""
    by = np.linspace(0.0, 1.0, STEPS)
    at = joints(hand, _between("open", "pinch", by))
    if not {"thumb", "index"} <= set(at):
        return {"pinch": 1.0}
    d = at["index"][:, -1] - at["thumb"][:, -1]
    far = np.linalg.norm(d, axis=1)
    wide = 2 / np.linalg.norm((d / far[:, None]) @ np.asarray(hand.frame) / np.maximum(half, 1e-4), axis=1)  # through its middle, from pad to pad
    if min(half) < hand.flesh["index"][1]:  # a card, a leaf, a pen: by its thin side, however the hand comes to it
        wide = 2 * min(half) + 0.0 * wide
    room = far - hand.flesh["index"][1] - hand.flesh["thumb"][1] - wide
    closes = np.nonzero(room <= 0.0)[0]
    k = 1.0 if not len(closes) else 0.0 if closes[0] == 0 else float(np.interp(0.0, [room[closes[0]], room[closes[0] - 1]], [by[closes[0]], by[closes[0] - 1]]))
    return {"pinch": round(k, 4), "open": round(1.0 - k, 4)} if k < 1.0 else {"pinch": 1.0}


def held(hand, middle, half) -> dict:
    """How far each finger is curled of a hand that has a thing in it, from flat to a fist: `middle`, from the wrist, and `half` its size in the hand's own ways."""
    by = np.linspace(0.0, 1.0, STEPS)
    at, out = joints(hand, _between("flat", "fist", by)), {}
    frame, wrist = np.asarray(hand.frame, float), np.asarray(hand.wrist, float)
    for f, p in at.items():
        thick = hand.flesh[f][1]
        p = (p - wrist) @ frame
        first = 1 if f != "thumb" else 2  # its root is in the palm
        rows = [p[:, i] + (p[:, i + 1] - p[:, i]) * s for i in range(first, p.shape[1] - 1) for s in (0.25, .5, .75, 1.0)]
        x = np.abs(np.stack(rows, 1) - middle) / (np.asarray(half, float) + thick)
        out_ = ((x ** SQUARE).sum(-1) ** (1 / SQUARE)).min(1) - 1.0
        meets = np.nonzero(out_ <= 0.0)[0]
        if not len(meets):
            out[f] = MEETS_NONE
        elif meets[0] == 0:  # it is in it as it lies flat: so far it can't be opened, or it comes out on the way
            free = np.nonzero(out_ > 0.0)[0]
            out[f] = 0.0 if not len(free) or f != "thumb" else float(by[free[0]])
        else:
            i = meets[0]
            out[f] = float(np.interp(0.0, [out_[i], out_[i - 1]], [by[i], by[i - 1]]))
    if (known := [out[f] for f in out if f != "thumb" and out[f] != MEETS_NONE]) and len(known) < 4:  # those that pass it by go as far as their neighbours
        out |= {f: max(known) for f in out if f != "thumb" and out[f] == MEETS_NONE}
    return {f: round(v, 4) for f, v in out.items()}
