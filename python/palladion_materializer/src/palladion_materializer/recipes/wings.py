"""Wings that open, beat and fold, whatever they are of: feathers, skin between fingers, or a dragon's.

A wing is an arm with a fan at its wrist, and a blade that goes back from both. A picture shows it half open and turned any way,
and a rigger gives it a chain of as many bones as it likes. Here it is laid out flat, straight to its side and level, and gets the
five bones of ``bodies``: one that says how it lies along the body, the upper arm, the forearm, and two for the fan. A feather
goes with where it grows and not with what is nearest, so that the fan shuts by its own angles.

Folding a sheet by the joints of its arm crumples it: the feathers of a real wing slide over one another, and a mesh has none
that could. So a wing that is shut is pushed together along its arm, with the fan laid back: it then has the outline and the
drawing of a folded wing, and lies as one smooth shield on the flank. ``folded`` measures how it lies there on this body."""

from __future__ import annotations

from typing import Mapping, NamedTuple

import numpy as np

from .bones import SIDES, Named, NotFound
from .rays import unit

UP = np.array([0.0, 0, 1])


class Laid(NamedTuple):
    its: Named
    points: np.ndarray
    turns: np.ndarray  # what each point was turned by
    how: dict  # what ``bodies.card`` folds and opens it by


def _smooth(v):
    v = np.clip(v, 0, 1)
    return v * v * (3 - 2 * v)


def _frame(along: np.ndarray, points: np.ndarray, back: np.ndarray) -> np.ndarray:
    """Columns: along the arm, back over the blade, and out of its upper side; ``back`` says roughly which way the blade goes."""
    u = unit(along)
    q = points - points.mean(0)
    q = q - np.outer(q @ u, u)
    v = np.linalg.svd(q, full_matrices=False)[2][0]
    v = unit(v - (v @ u) * u)
    v = v if v @ back > 0 else -v
    return np.stack([u, v, np.cross(u, v)], 1)


def _about(axis: np.ndarray, angle: np.ndarray) -> np.ndarray:
    """Turns by each angle about one axis."""
    k = unit(axis)
    m = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]])
    s, c = np.sin(angle)[:, None, None], np.cos(angle)[:, None, None]
    return np.eye(3) + s * m + (1 - c) * (m @ m)


def _axis(r: np.ndarray) -> tuple[np.ndarray, float]:
    angle = float(np.arccos(np.clip((np.trace(r) - 1) / 2, -1, 1)))
    if angle < 1e-6:
        return UP, 0.0
    axis = np.array([r[2, 1] - r[1, 2], r[0, 2] - r[2, 0], r[1, 0] - r[0, 1]])
    if np.linalg.norm(axis) < 1e-6:
        axis = np.linalg.eigh((r + r.T) / 2)[1][:, -1]
    return unit(axis), angle


#: How far back the fan's front edge goes from straight aside, on a wing that is open.
SWEPT = np.radians(14)


def _wide(body: np.ndarray, cell: float) -> dict[tuple[int, int], tuple[float, float]]:
    """How far a body goes to its left and to its right, by where one looks from its side."""
    out: dict = {}
    for y, z, x in zip(*np.round(body[:, 1:] / cell).astype(int).T, body[:, 0]):
        a, b = out.get((y, z), (0.0, 0.0))
        out[y, z] = max(a, x), max(b, -x)
    return out


def _smoothed(v: np.ndarray, points: np.ndarray, faces: np.ndarray, far: float) -> np.ndarray:
    """A number of each point, evened out over so far along the surface."""
    from scipy.sparse import coo_matrix, diags

    a, b = np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]).T
    near = coo_matrix((np.ones(2 * len(a)), (np.r_[a, b], np.r_[b, a])), (len(v), len(v))).tocsr() > 0
    near = diags(1 / np.maximum(np.asarray(near.sum(1)).ravel(), 1)) @ near
    step = max(float(np.linalg.norm(points[a] - points[b], axis=1).mean()), 1e-9)
    for _ in range(min(round(2 * (far / step) ** 2), 80)):
        v = 0.5 * v + 0.5 * (near @ v)
    return v


def laid(its: Named, points: np.ndarray, faces: np.ndarray, tall: float) -> Laid:
    """``points`` are one a place.""" 
    points, turns = points.copy(), np.repeat(np.eye(3)[None], len(points), 0)
    names, at = its.names, {n: p for n, p in zip(its.names, its.places)}
    wing = {s: [i for i, n in enumerate(names) if n.startswith(f"{s} wing ")] for s, _ in SIDES}
    if any(len(w) < 2 for w in wing.values()):
        raise NotFound("a wing is one bone")
    trunk = [i for i, n in enumerate(names) if n == "hips" or n.startswith("spine")]
    body = points[its.weights[:, trunk].sum(1) > 0.5]
    keep = [i for i in range(len(names)) if i not in {*wing["left"], *wing["right"]}]
    out = Named([names[i] for i in keep], [], its.places[keep], its.weights[:, keep])
    out.parents = [out.names.index(names[its.parents[i]]) if its.parents[i] >= 0 else -1 for i in keep]
    cell = 0.03 * tall
    wide = _wide(points[its.weights[:, trunk].sum(1) > 0.9], cell)
    for side, sign in SIDES:
        chain = its.places[wing[side]]
        much = its.weights[:, wing[side]].sum(1)
        on = np.flatnonzero(much > 0.5)
        if len(on) < 50:
            raise NotFound(f"no skin goes with its {side} wing")
        q = points[on]
        # Its shoulder is where the arm comes out of the body, whatever the rigger has inside.
        near = np.abs(body - chain[0])
        near = body[(near[:, 1] < 0.12 * tall) & (near[:, 2] < 0.12 * tall)]
        half = float(np.quantile(np.abs(near[:, 0]), 0.8)) if len(near) > 20 else abs(chain[0][0])
        a, b = sign * chain[0][0], sign * chain[1][0]
        root = chain[0] + np.clip((0.75 * half - a) / max(b - a, 1e-6), 0, 0.6) * (chain[1] - chain[0])
        line = np.array([root, *chain[1:]])
        # Its wrist: where the arm is furthest from the straight way to the tip, on the side that the blade is not.
        tip = q[int(np.argmax(np.linalg.norm(q - root, axis=1)))]
        way = tip - root
        line = np.array([*line, tip])
        away = line - root - np.outer((line - root) @ way / (way @ way), way)
        blade = q.mean(0) - line[:-1].mean(0)
        blade = blade - (blade @ way) / (way @ way) * way
        ahead = -(away @ unit(blade))
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
        k = int(np.argmax(ahead))
        t = far[k] / far[-1] if ahead[k] > 0.05 * far[-1] and 0.25 < far[k] / far[-1] < 0.8 else 0.5
        point = lambda v: np.array([np.interp(v * far[-1], far, line[:, i]) for i in range(3)])  # noqa: E731, B023
        wrist, elbow = point(t), point(t / 2)
        # The arm with its feathers goes as one, and the fan by its angle about the wrist.
        inner = q[(q - wrist) @ unit(wrist - root) < 0]
        arm = _frame(wrist - root, inner if len(inner) > 50 else q, blade)
        level = np.stack([(sign, 0, 0), (0, 1.0, 0), np.cross((sign, 0, 0), (0, 1.0, 0))], 1)
        go = level @ arm.T
        local = (q - root) @ go.T * (sign, 1, 1)  # out, back, up
        w = (wrist - root) @ go.T * (sign, 1, 1)
        end = (tip - root) @ go.T * (sign, 1, 1)
        aside = np.arctan2(local[:, 1] - w[1], local[:, 0] - w[0])
        aside = np.where(aside < -np.pi / 2, aside + 2 * np.pi, aside)
        lead = float(np.arctan2(end[1] - w[1], end[0] - w[0]))
        reach = float(np.linalg.norm(end - w))
        begins = max(np.radians(95), lead + np.radians(30))
        fan = np.clip((begins - aside) / (begins - lead), 0, 1)
        r = np.linalg.norm(local[:, :2] - w[:2], axis=1)
        blend = 0.12 * w[0]
        fan = np.where(r < blend, _smooth((local[:, 0] - w[0]) / blend / 2 + 0.5) * (1 - _smooth(r / blend)) + fan * _smooth(r / blend), fan)
        # Laid open: the fan by what its front edge lacks, and level with the arm.
        opens = min(SWEPT - lead, 0.0) if lead > SWEPT else 0.0
        lifts = np.arctan2(end[2] - w[2], max(np.hypot(*(end - w)[:2]), 1e-9))
        c, s = np.cos(fan * opens), np.sin(fan * opens)
        spin = np.zeros((len(q), 3, 3))
        spin[:, 0, 0], spin[:, 0, 1], spin[:, 1, 0], spin[:, 1, 1], spin[:, 2, 2] = c, -s, s, c, 1
        edge = np.array([np.cos(lead), np.sin(lead), 0])
        drop = _about(np.cross(edge, UP), -lifts * fan)
        bent = np.einsum("nij,njk->nik", spin, drop)
        flat = np.einsum("nij,nj->ni", bent, local - w) + w
        mirror = np.diag([sign, 1.0, 1.0])
        whole = mirror @ bent @ mirror @ go
        # Into the body by its own turn's share, so that the skin between is neither pinched nor torn.
        # What lies outside the body's own outline is wing, a feather beside the flank, too.
        at_side = np.array([wide.get((y, z), (-1.0, -1.0))[sign < 0] for y, z in np.round(q[:, 1:] / cell).astype(int)])
        outside = np.where(at_side < 0, 1.0, (sign * q[:, 0] - at_side) / (0.10 * w[0]))
        held = np.zeros(len(points))
        held[on] = np.clip(np.maximum(outside, local[:, 0] / (0.25 * w[0])), 0, 1) * _smooth((much[on] - 0.5) * 4)
        held = _smooth(_smoothed(held, points, faces, 0.05 * w[0]))[on]
        axis, angle = _axis(go)
        part = _about(axis, angle * held)
        turned = np.einsum("nij,njk->nik", part @ go.T, whole)
        shift = np.einsum("nij,nj->ni", turned, q - root)
        fanned = flat * (sign, 1, 1)
        points[on], turns[on] = root + fanned * held[:, None] + shift * (1 - held[:, None]), turned
        # Which bone moves what.
        out_ = np.abs(local[:, 0]) if opens == 0 else local[:, 0]
        mid = (elbow - root) @ go.T * (sign, 1, 1)
        upper = 1 - _smooth((out_ - mid[0]) / (0.5 * w[0]) + 0.5)
        hats = np.stack([np.clip(1 - 2 * fan, 0, 1), 1 - np.abs(2 * fan - 1), np.clip(2 * fan - 1, 0, 1)], 1)
        share = np.stack([0 * fan, hats[:, 0] * upper, hats[:, 0] * (1 - upper), hats[:, 1], hats[:, 2]], 1) * held[:, None]
        weights = out.weights.copy()
        off = weights.sum(1)
        hung = out.names.index(names[its.parents[wing[side][0]]])
        weights[:, hung] += much * (off < 1e-3)
        weights[on] = weights[on] / np.maximum(weights[on].sum(1, keepdims=True), 1e-9) * (1 - held[:, None])
        more = np.zeros((len(points), 5))
        more[on] = share
        low = np.flatnonzero((much > 0) & (much <= 0.5))
        weights[low] /= np.maximum(weights[low].sum(1, keepdims=True), 1e-9)
        first = len(out.names)
        fan_at = w + 0.12 * reach * np.array([np.cos(lead + opens), np.sin(lead + opens), 0])
        here = [root, root, root + (mid * (sign, 1, 1)), root + w * (sign, 1, 1), root + fan_at * (sign, 1, 1)]
        out = Named([*out.names, *(f"{side} wing {k}" for k in range(1, 6))], [*out.parents, hung, *range(first, first + 4)], np.concatenate([out.places, here]), np.concatenate([weights, more], 1))
    how = folded(out, points, tall)
    return Laid(out, points, turns, how)


def folded(its: Named, points: np.ndarray, tall: float) -> dict[str, float]:
    """How far a wing is turned, pushed together and shortened so that it lies on the flank; the same for both sides."""
    names, best = its.names, []
    at = dict(zip(names, its.places))
    trunk = [i for i, n in enumerate(names) if n == "hips" or n.startswith("spine")]
    own = its.weights[:, trunk].sum(1) > 0.6
    body = points[own]
    mid = body.mean(0)
    # Which way its trunk goes: its longest, between head and tail.
    q = body[:, 1:] - mid[1:]
    axis = np.linalg.svd(q - q.mean(0), full_matrices=False)[2][0]
    axis = axis if axis[0] > 0 else -axis
    slope = float(np.arctan2(-axis[1], axis[0]))  # down to its tail
    long = float(np.ptp(q @ axis))
    out = {"slope": slope}
    for side, sign in SIDES:
        mine = [names.index(f"{side} wing {k}") for k in range(1, 6)]
        on = its.weights[:, mine].sum(1) > 0.95
        root, wrist, tip_joint = at[f"{side} wing 2"], at[f"{side} wing 4"], at[f"{side} wing 5"]
        p = points[on]
        p, share = p[:: max(len(p) // 1500, 1)], its.weights[on][:: max(len(p) // 1500, 1)][:, mine]
        # The body beside it: how wide it is so far back and so high, in the frame of its trunk.
        flank = body - root
        back, up = flank[:, 1:] @ axis, flank[:, 1:] @ np.array([-axis[1], axis[0]])
        deep = float(up.max() - up.min())
        cell = 0.04 * long
        wide: dict = {}
        for b, u, x in zip((back / cell).round().astype(int), (up / cell).round().astype(int), sign * body[:, 0]):
            wide[b, u] = max(wide.get((b, u), 0.0), float(x))
        reach = float(np.abs(p[:, 0] - root[0]).max())
        span = abs(wrist[0] - root[0])
        height = min(0.62 * deep, 0.8 * span)
        blade = np.quantile(p[:, 1] - root[1], 0.98)
        fan = reach - span
        sweep = np.radians(78) - float(np.arctan2(tip_joint[1] - wrist[1], abs(tip_joint[0] - wrist[0])))
        squeeze = height / max(span * 1.15, 1e-6)
        rest = max(long - float(-back.min()), 0.4 * long)  # from the shoulder to the trunk's end
        short = min(1.0, 1.25 * rest / max(blade, fan * 0.95))
        found = None
        for roll in np.radians(np.arange(50, 111, 5)):
            for yaw in np.radians(np.arange(-20, 21, 4)):
                pose = _posed(p - root, share, sign, wrist - root, tip_joint - root, roll, yaw, squeeze, short, sweep)
                b, u = (pose[:, 1] / cell).round().astype(int), (pose[:, 2] / cell).round().astype(int)
                has = np.array([wide.get(k, np.nan) for k in zip(b.tolist(), u.tolist())])
                off = sign * pose[:, 0] + sign * root[0] - has
                ok = np.isfinite(off)
                if ok.sum() < 20:
                    continue
                off = off[ok]
                cost = float(np.mean(np.where(off < 0, -1.6 * off, off))) / long + 0.15 * float(1 - ok.mean()) + 0.01 * abs(yaw)
                if found is None or cost < found[0]:
                    found = cost, roll, yaw
        best.append((*(found or (0, np.radians(80), 0.0))[1:], squeeze, short, sweep))
    roll, yaw, squeeze, short, sweep = np.mean(best, 0)
    return out | {"roll": float(roll), "yaw": float(yaw), "squeeze": float(squeeze), "short": float(short), "sweep": float(sweep)}


def _posed(p, share, sign, wrist, fan, roll, yaw, squeeze, short, sweep):
    """The points of a wing about its shoulder, folded, before it is laid along the trunk (``bodies.card`` says the same in lines)."""
    def about_z(q, at, a):
        c, s = np.cos(a), np.sin(a)
        d = q - at
        return at + np.stack([c * d[:, 0] - s * d[:, 1], s * d[:, 0] + c * d[:, 1], d[:, 2]], 1)

    half = sign * sweep / 2
    four = about_z(p, wrist, half)
    five = about_z(about_z(p, fan, half), wrist, half)
    q = p * share[:, :3].sum(1, keepdims=True) + four * share[:, 3:4] + five * share[:, 4:5]
    q = q * (squeeze, short, 1)
    a = sign * roll
    q = np.stack([np.cos(a) * q[:, 0] + np.sin(a) * q[:, 2], q[:, 1], -np.sin(a) * q[:, 0] + np.cos(a) * q[:, 2]], 1)
    c, s = np.cos(sign * yaw), np.sin(sign * yaw)
    return np.stack([c * q[:, 0] - s * q[:, 1], s * q[:, 0] + c * q[:, 1], q[:, 2]], 1)


__all__ = ["Laid", "folded", "laid"]
