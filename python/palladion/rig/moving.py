"""How a body gets from one way to stand to the next: at each moment in balance, as `balance` has it, and with what it weighs in motion.

**What moves is held by the ground as well.** To have the body gather speed the ground has to push it, and that comes to the same as weight that comes down elsewhere: who starts forward presses his heels, who falls
gathers speed because his weight comes down beyond his feet. So all the moments of a stretch of an act are worked out together, each with those before and after it. From that alone the weight goes over the foot that stays
before the other one is lifted, a deep squat takes the time that it takes, and a body that leaned into what gives way under its hands goes after it (`falling`).

**It knows what comes.** The body is on its way before the hand has to be there, as people are who know what they do. What nobody could know, a thing that gives way, is the begin of another stretch: with the speed that he then has."""

from __future__ import annotations

import math

import numpy as np

from .balance import _ROWS, WAYS, Bearing, Body, Told, comes_down, edges, legs_may, stands, trouble

#: How fast what falls gathers speed, a second for each second, by how high the middle of the head is: of somebody grown that is some 1.6 metres, however long the legs are drawn.
FALLS_AT = 6.1
#: How dear it is that a way changes its speed, by `WAYS`, a second for each second: the longer a part takes to anywhere, the dearer.
HEAVY = np.array([.020, .022, .021, .016, .012, .024, .006, .011, .020, .012, .012, .012, .012, .02, .02, .02, .02])
#: No part gathers more speed than so much, by `WAYS`, a second for each second, or hardly: how dear what is more is.
AT_ONCE = np.array([18, 18, 18, 70, 70, 70, 70, 70, 70, 12, 12, 12, 12, 99, 99, 99, 99.0]), np.array([.12, .12, .12, .04, .04, .04, .04, .04, .04, .14, .14, .14, .14, 0, 0, 0, 0])
#: How much more so of a shoulder whose arm hangs: nobody throws his arms up to keep his balance where a pose has him out of it.
IDLE = 14.0
#: From what share of its weight on it is dear to have the body gather speed upwards or let it down, and how dear.
LETS_DOWN = .32, 1.6
#: How dear it is to have an arm go out or in while it works, a length of it in a second, for the whole of a force: the legs drive, and the arms hand that on.
DRIVES = .16


def goes(body: Body, told: Told, step: float, start: np.ndarray, speed: np.ndarray, guess: np.ndarray, rounds: int = 22) -> Bearing:
    """The ways through moments that are `step` seconds apart, from `start`, which it is at the first of them with a `speed`, by `WAYS` a second. It looks for them from a `guess`, and comes to rest at the last."""
    key = tuple(v.tobytes() if isinstance(v, np.ndarray) else v for v in (*vars(body).values(), *(getattr(told, w) for w in _ROWS), step, start, speed, guess, rounds))
    if key not in _KNOWN:
        while len(_KNOWN) >= 32:
            del _KNOWN[next(iter(_KNOWN))]
        _KNOWN[key] = _goes(body, told, step, start, speed, guess, rounds)
    return _KNOWN[key]


_KNOWN: dict = {}  # what was found last: an act is worked out again where the script comes to it


def _goes(body: Body, told: Told, step: float, start: np.ndarray, speed: np.ndarray, guess: np.ndarray, rounds: int) -> Bearing:
    n, k, h, G = told.n, len(WAYS), 1e-5, FALLS_AT * body.head[2]
    free = ~told.held
    free[0] = False
    free[:, 13:] = False
    if not body.has_arms:
        free[:, 9:13] = False
    ways = np.flatnonzero(free.any(0))
    m = len(ways)
    x = np.where(free, guess, told.wants)
    x[0] = start
    each, few = told.rows(np.tile(np.arange(n), m + 1)), told.rows(np.tile(np.arange(n), 3))
    may = legs_may(body)
    longs, long3 = np.tile(may, (n * (m + 1), 1)), np.tile(may, (n * 3, 1))
    by = np.concatenate([np.zeros((1, k)), h * np.eye(k)[ways]])[:, None]
    mask = free[:, None, ways]
    first = stands(body, told.rows([0]), (start - speed * step)[None])
    begins = first.middle[0], (start - speed * step)
    force = told.force * told.on[..., None]
    strong = np.linalg.norm(force, axis=-1)
    along = force / np.maximum(strong, 1e-9)[..., None]
    drives = DRIVES * np.sqrt(strong) / (body.A * 2 * step)
    drives[[0, -1]] = 0.0
    heavy = np.tile(HEAVY, (n, 1))
    heavy[:, 9:13] *= 1.0 + IDLE * np.repeat(1.0 - told.on, 2, 1)
    heavy = heavy[:, ways] / step ** 2

    def look(x) -> tuple:
        """What is dear, and how that changes with the ways of the moment before, its own and the next."""
        b = stands(body, each, (x[None] + by).reshape(-1, k))
        com = b.middle.reshape(m + 1, n, 3)
        C = np.moveaxis(com[1:] - com[:1], 0, 2) / h * mask  # n x 3 x m
        S = b.shoulders.reshape(m + 1, n, 2, 3)
        c = np.concatenate([begins[0][None], com[0], com[0, -1:]])
        going = (c[2:] - 2 * c[1:-1] + c[:-2]) / step ** 2 / G
        each.going[:] = np.tile(going, (m + 1, 1))
        b.comes_down = comes_down(each, b)
        rows = trouble(body, each, b, longs).reshape(m + 1, n, -1)
        r, J = rows[0], np.moveaxis(rows[1:] - rows[:1], 0, 2) / h * mask
        b3 = b.rows(np.tile(np.arange(n), 3))
        few.going[:] = np.tile(going, (3, 1)) + np.repeat(h * np.eye(3), n, 0)
        b3.comes_down = comes_down(few, b3)
        Ra = np.moveaxis(trouble(body, few, b3, long3).reshape(3, n, -1) - r[None], 0, 2) / h / step ** 2 / G  # n x rows x 3
        up = np.maximum(np.abs(going[:, 2]) - LETS_DOWN[0], 0.0)
        r = np.concatenate([r, LETS_DOWN[1] * up[:, None]], 1)
        J = np.concatenate([J, np.zeros((n, 1, m))], 1)
        more = np.zeros((n, 1, 3))
        more[:, 0, 2] = LETS_DOWN[1] * np.sign(going[:, 2]) * (up > 0) / step ** 2 / G
        Ra = np.concatenate([Ra, more], 1)
        z = np.zeros((1, 3, m))
        Jm = Ra @ np.concatenate([z, C[:-1]])
        Jp = Ra @ np.concatenate([C[1:], z])
        J = J - 2 * Ra @ C
        J[-1] += Ra[-1] @ C[-1]
        # The ways' own changes of speed.
        X = np.concatenate([begins[1][None], x, x[-1:]])[:, ways]
        gathers = X[2:] - 2 * X[1:-1] + X[:-2]
        much = np.abs(gathers) / step ** 2 - AT_ONCE[0][ways]
        more = AT_ONCE[1][ways] / step ** 2 * (much > 0)
        r = np.concatenate([r, heavy * gathers + more * step ** 2 * np.sign(gathers) * np.maximum(much, 0.0)], 1)
        E = np.eye(m) * (heavy + more)[:, None]
        J = np.concatenate([J, -2 * E * mask], 1)
        J[-1, -m:] += E[-1] * mask[-1]
        Jm = np.concatenate([Jm, E * np.concatenate([0 * mask[:1], mask[:-1]])], 1)
        Jp = np.concatenate([Jp, E * np.concatenate([mask[1:], 0 * mask[:1]])], 1)
        # How fast the arms go out and in that work.
        if body.has_arms and strong.any():
            D = told.hands - S[0]
            dS = -np.moveaxis(S[1:] - S[:1], 0, 3) / h * mask[:, None]  # n x 2 x 3 x m
            d = np.zeros((n, 2))
            d[1:-1] = (along[1:-1] * (D[2:] - D[:-2])).sum(-1) * drives[1:-1]
            w = (along * drives[..., None])[:, :, None]
            r = np.concatenate([r, d], 1)
            J = np.concatenate([J, np.zeros((n, 2, m))], 1)
            Jm = np.concatenate([Jm, np.concatenate([np.zeros((1, 2, m)), -(w[1:] @ dS[:-1])[:, :, 0]])], 1)
            Jp = np.concatenate([Jp, np.concatenate([(w[:-1] @ dS[1:])[:, :, 0], np.zeros((1, 2, m))])], 1)
        return b, r, Jm, J, Jp

    b, *now = look(x)
    cost, damp = float((now[0] ** 2).sum()), 1e-3
    for _ in range(rounds):
        r, Jm, J, Jp = now
        t = lambda a: np.swapaxes(a, 1, 2)  # noqa: E731
        g = (t(J) @ r[..., None])[..., 0]
        g[1:] += (t(Jp[:-1]) @ r[:-1, :, None])[..., 0]
        g[:-1] += (t(Jm[1:]) @ r[1:, :, None])[..., 0]
        B0 = t(J) @ J
        B0[1:] += t(Jp[:-1]) @ Jp[:-1]
        B0[:-1] += t(Jm[1:]) @ Jm[1:]
        B1 = np.zeros((n, m, m))
        B1[:-1] = t(J[:-1]) @ Jp[:-1] + t(Jm[1:]) @ J[1:]
        B2 = np.zeros((n, m, m))
        if n > 2:
            B2[:-2] = t(Jm[1:-1]) @ Jp[1:-1]
        i = np.arange(m)
        B0[:, i, i] += damp * (B0[:, i, i] + 1e-3) + ~free[:, ways]
        go = -_banded(B0, B1, B2, g) * free[:, ways]
        go *= min(1.0, .5 / max(float(np.abs(go).max()), 1e-12))
        new = x.copy()
        new[:, ways] += go
        b_, *then = look(new)
        c = float((then[0] ** 2).sum())
        if c < cost:
            gained, x, b, now, cost, damp = cost - c, new, b_, then, c, max(damp * .2, 1e-9)
            if gained < 1e-5 * (1 + cost):
                break
        else:
            damp = min(damp * 8.0, 1e6)
            if np.abs(go).max() < 1e-5:
                break
    return b.rows(np.arange(n))


def _banded(B0: np.ndarray, B1: np.ndarray, B2: np.ndarray, g: np.ndarray) -> np.ndarray:
    """What solves a system whose rows go with the two before and the two after them: blocks on its diagonal, one off it and two."""
    n, m = g.shape
    if n % 2:
        one = np.eye(m)[None]
        B0, B1, B2, g = np.concatenate([B0, one]), np.concatenate([B1, 0 * one]), np.concatenate([B2, 0 * one]), np.concatenate([g, np.zeros((1, m))])
    a, o, e = slice(0, None, 2), slice(1, None, 2), 2 * m
    p = len(g) // 2
    D, E = np.zeros((p, e, e)), np.zeros((p, e, e))
    D[:, :m, :m], D[:, m:, m:], D[:, :m, m:], D[:, m:, :m] = B0[a], B0[o], B1[a], np.swapaxes(B1[a], 1, 2)
    E[:, :m, :m], E[:, m:, :m], E[:, m:, m:] = B2[a], B1[o], B2[o]
    y, U = g.reshape(p, e).copy(), []
    for i in range(p):
        got = np.linalg.solve(D[i], np.concatenate([E[i], y[i][:, None]], 1))
        U.append(got[:, :e])
        y[i] = got[:, e]
        if i + 1 < p:
            D[i + 1] -= E[i].T @ U[i]
            y[i + 1] -= E[i].T @ y[i]
    for i in range(p - 2, -1, -1):
        y[i] -= U[i] @ y[i + 1]
    return y.reshape(-1, m)[:n]


__all__ = ["FALLS_AT", "goes"]
