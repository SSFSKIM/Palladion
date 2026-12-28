"""Wings that open, beat and fold, whatever they are of: feathers, skin between fingers, or a dragon's.

A wing is an arm with a fan at its wrist, and a blade that goes back from both. A picture shows it half open and turned any way,
and a rigger gives it a chain of as many bones as it likes. Here it is laid out flat, straight to its side and level, and gets the
five bones of ``bodies``: one that says how it lies along the body, the upper arm, the forearm, and two for the fan. A feather
goes with where it grows and not with what is nearest, so that the fan shuts by its own angles.

Folding a sheet by the joints of its arm crumples it: the feathers of a real wing slide over one another, and a mesh has none
that could. So a wing that is shut is pushed together along its arm, with the fan laid back: it then has the outline and the
drawing of a folded wing, and lies as one smooth shield on the flank. ``folded`` measures how it lies there on this body."""

from __future__ import annotations

from typing import NamedTuple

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


def _shoulder(much: np.ndarray, points: np.ndarray, arm: float) -> np.ndarray:
    """A smooth hold through the whole shoulder. A mesh can run from dense feather tips to sparse
    triangles on the breast in one edge, so diffuse in space, not in a fixed number of neighbours."""
    from scipy.ndimage import gaussian_filter, map_coordinates

    cell = max(.04 * arm, np.ptp(points, axis=0).max() / 160)
    at = (points - points.min(0)) / cell
    grid = np.round(at).astype(int)
    shape = grid.max(0) + 2
    fill = np.zeros((*shape, 2))
    np.add.at(fill, tuple(grid.T), np.column_stack([much, np.ones_like(much)]))
    fill /= np.maximum(fill[..., 1:], 1)
    blurred = gaussian_filter(fill, (0.12 * arm / cell,) * 3 + (0,))
    held, total = (map_coordinates(x, at.T, order=1) for x in np.moveaxis(blurred, -1, 0))
    return _smooth((held / np.maximum(total, 1e-12) - .04) / .92)


class Arm(NamedTuple):
    """A wing as it was drawn: where its arm comes out of the body, where it has its wrist, its tip, and which way its blade goes from it."""

    shoulder: np.ndarray
    elbow: np.ndarray
    wrist: np.ndarray
    tip: np.ndarray
    blade: np.ndarray


def _arm(chain: np.ndarray, points: np.ndarray, body: np.ndarray, sign: float, tall: float) -> Arm:
    """From the rigger's ``chain``, of any number of bones, and what it moves. Of its wrist one can be sure: there the arm is furthest from the straight way to
    the tip, on the side that the blade is not. A wing that is drawn straight has it half-way."""
    beside = body[(np.abs(body - chain[0])[:, 1:] < 0.12 * tall).all(1)]
    half = float(np.quantile(np.abs(beside[:, 0]), 0.8)) if len(beside) > 20 else abs(chain[0][0])
    a, b = sign * chain[0][0], sign * chain[1][0]
    shoulder = chain[0] + np.clip((0.75 * half - a) / max(b - a, 1e-6), 0, 0.6) * (chain[1] - chain[0])
    tip = points[int(np.argmax(np.linalg.norm(points - shoulder, axis=1)))]
    line, way = np.array([shoulder, *chain[1:], tip]), tip - shoulder
    blade = points.mean(0) - line[:-1].mean(0)
    blade = blade - (blade @ way) / (way @ way) * way
    ahead = -((line - shoulder) @ unit(blade))
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
    share = far[int(np.argmax(ahead))] / far[-1]
    share = share if ahead.max() > 0.05 * far[-1] and 0.25 < share < 0.8 else 0.5
    elbow, wrist = (np.array([np.interp(v * far[-1], far, line[:, i]) for i in range(3)]) for v in (share / 2, share))
    return Arm(shoulder, elbow, wrist, tip, blade)


def laid(its: Named, points: np.ndarray, faces: np.ndarray, tall: float) -> Laid:
    """``points`` are one a place."""
    points, turns, names = points.copy(), np.repeat(np.eye(3)[None], len(points), 0), its.names
    wing = {s: [i for i, n in enumerate(names) if n.startswith(f"{s} wing ")] for s, _ in SIDES}
    keep = [i for i in range(len(names)) if i not in {*wing["left"], *wing["right"]}]
    out = Named([names[i] for i in keep], [], its.places[keep], its.weights[:, keep])
    out.parents = [out.names.index(names[its.parents[i]]) if its.parents[i] >= 0 else -1 for i in keep]
    aloft = not any(" leg " in n for n in names)
    trunk, cell = _trunk(its, points), 0.03 * tall
    body, wide = points[trunk > 0.5], _wide(points[trunk > 0.9], cell)
    for side, sign in SIDES:
        much = its.weights[:, wing[side]].sum(1)
        on = np.flatnonzero(much > 0.5)
        if len(on) < 50:
            raise NotFound(f"no skin goes with its {side} wing")
        q = points[on]
        arm = _arm(its.places[wing[side]], q, body, sign, tall)
        root = arm.shoulder
        inner = q[(q - arm.wrist) @ (arm.wrist - root) < 0]
        go = np.stack([(sign, 0, 0), (0, 1.0, 0), (0, 0, sign)], 1) @ _frame(arm.wrist - root, inner if len(inner) > 50 else q, arm.blade).T
        here = lambda p: (p - root) @ go.T * (sign, 1, 1)  # out along the arm, back over the blade, up  # noqa: E731, B023
        if aloft:
            # The root of a spread wing can run the length of the back. Interpolate its whole turn
            # across the surface, including points on the trunk side of the rigger's boundary.
            held = _shoulder(much, points, here(arm.wrist)[0])
            on = np.flatnonzero(held > 1e-3)
            q, held = points[on], held[on]
        local, elbow, w, end = here(q), here(arm.elbow), here(arm.wrist), here(arm.tip)
        fan, lead = _fan(local, w, end, aloft)
        if aloft:
            fan *= held
        # Laid open: the arm with its feathers goes as one, and the fan by what its front edge lacks, and level with the arm.
        opens, edge = min(SWEPT - lead, 0.0), np.array([np.cos(lead), np.sin(lead), 0])
        lifts = np.arctan2(end[2] - w[2], max(np.hypot(*(end - w)[:2]), 1e-9))
        bent = _about(UP, fan * opens) @ _about(np.cross(edge, UP), -lifts * fan)
        flat = (np.einsum("nij,nj->ni", bent, local - w) + w) * (sign, 1, 1)
        # What lies outside the body's own outline is wing, a feather beside the flank, too. Into the body it goes by its own turn's share, so that the skin
        # between is neither pinched nor torn.
        if not aloft:
            at_side = np.array([wide.get(k, (-1.0, -1.0))[sign < 0] for k in map(tuple, np.round(q[:, 1:] / cell).astype(int).tolist())])
            outside = np.where(at_side < 0, 1.0, (sign * q[:, 0] - at_side) / (0.10 * w[0]))
            held = np.zeros(len(points))
            held[on] = np.clip(np.maximum(outside, local[:, 0] / (0.25 * w[0])), 0, 1) * _smooth((much[on] - 0.5) * 4)
            held = _smooth(_smoothed(held, points, faces, 0.05 * w[0]))[on]
        axis, angle = _axis(go)
        mirror = np.diag([sign, 1.0, 1.0])
        turn = _about(axis, angle * held) @ go.T
        turned = turn @ mirror @ bent @ mirror @ go
        if aloft:
            # Take the shoulder's share of the turn once. Mixing the fully turned point back in as
            # well lifts a ridge out of the back when the wing counter-turns to level in a glide.
            points[on] = root + np.einsum("nij,nj->ni", turn, flat)
        else:
            points[on] = root + flat * held[:, None] + np.einsum("nij,nj->ni", turned, q - root) * (1 - held[:, None])
        turns[on] = turned
        # Which bone moves what: the arm by how far out it is, the fan by its angle.
        upper = 1 - _smooth((local[:, 0] - elbow[0]) / (0.5 * w[0]) + 0.5)
        rest = np.clip(1 - 2 * fan, 0, 1)
        share = np.zeros((len(points), 5))
        share[on] = np.stack([0 * fan, rest * upper, rest * (1 - upper), 1 - np.abs(2 * fan - 1), np.clip(2 * fan - 1, 0, 1)], 1) * held[:, None]
        first, hung = len(out.names), out.names.index(names[its.parents[wing[side][0]]])
        weights = out.weights.copy()
        weights[weights.sum(1) < 1e-3, hung] += much[weights.sum(1) < 1e-3]
        some = much > 0
        some[on] = True
        weights[some] *= (1 - share[some].sum(1, keepdims=True)) / np.maximum(weights[some].sum(1, keepdims=True), 1e-9)
        fingers = w + 0.12 * np.linalg.norm(end - w) * np.array([np.cos(lead + opens), np.sin(lead + opens), 0])
        joints = [root + p * (sign, 1, 1) for p in (np.zeros(3), np.zeros(3), elbow, w, fingers)]
        out = Named([*out.names, *(f"{side} wing {k}" for k in range(1, 6))], [*out.parents, hung, *range(first, first + 4)], np.concatenate([out.places, joints]),
                    np.concatenate([weights, share], 1))
    return Laid(out, points, turns, folded(out, points))


def _trunk(its: Named, points: np.ndarray) -> np.ndarray:
    """How much each point is of the trunk. A rigger gives the breast to the neck and the flanks to the legs, so theirs is what is no higher than the shoulders."""
    names, hips = its.names, its.places[its.names.index("hips")]
    shoulder = np.mean([its.places[names.index(f"{s} wing 1")] for s, _ in SIDES], 0)
    low = points[:, 2] < shoulder[2] + 0.1 * np.ptp(points[:, 2])
    near = np.linalg.norm(points - hips, axis=1) < 0.5 * np.ptp(points[:, 2])
    much = lambda *of: its.weights[:, [i for i, n in enumerate(names) if n.startswith(of)]].sum(1)  # noqa: E731
    return much("hips", "spine") + much("neck") * low + much("tail") * near + much(*(f"{s}{f} leg 1" for s, _ in SIDES for f in ("", " front", " hind"))) * near



def _fan(local: np.ndarray, wrist: np.ndarray, tip: np.ndarray, aloft: bool) -> tuple[np.ndarray, float]:
    """How far each point is round the wrist from the last feather of the arm, 0, to the wing's front edge, 1; and which way that goes."""
    away = local[:, :2] - wrist[:2]
    round_ = np.arctan2(away[:, 1], away[:, 0])
    round_ = np.where(round_ < -np.pi / 2, round_ + 2 * np.pi, round_)
    lead = float(np.arctan2(tip[1] - wrist[1], tip[0] - wrist[0]))
    begins = max(np.radians(95), lead + np.radians(30))
    fan = np.clip((begins - round_) / (begins - lead), 0, 1)
    near = 0.12 * wrist[0]  # at the wrist itself every angle is there: over it the one passes into the other
    if aloft:  # ahead of the wrist there is no fan angle: continue the blend along the leading edge
        away[:, 1] = np.maximum(away[:, 1], 0.0)
    r = _smooth(np.linalg.norm(away, axis=1) / near)
    return fan * r + _smooth(away[:, 0] / near / 2 + 0.5) * (1 - r), lead


def folded(its: Named, points: np.ndarray) -> dict[str, float]:
    """How far a wing is turned, pushed together and shortened so that it lies on the flank; the same for both sides."""
    names, best = its.names, []
    at = dict(zip(names, its.places))
    body = points[_trunk(its, points) > 0.6]
    # Which way its trunk goes: from the shoulders to its rump or to where its tail begins, whichever is further.
    legs = its.weights[:, [i for i, n in enumerate(names) if " leg " in n]].sum(1)
    back = points[(_trunk(its, points) > 0.6) & (legs < 0.3)][:, 1:] - np.mean([at[f"{s} wing 2"] for s, _ in SIDES], 0)[1:]
    far = np.linalg.norm(back, axis=1) * (back[:, 0] > 0)
    axis = unit(back[far >= np.quantile(far, 0.98)].mean(0))
    # Its wrist lies below the shoulder, on the breast: from there the fan goes up a little to end at the tail.
    down = min(0.3 * float(np.ptp(body[:, 1:] @ (-axis[1], axis[0]))) / float(far.max()), 0.5)
    axis = np.array([np.cos(a := np.clip(np.arctan2(axis[1], axis[0]) + np.arcsin(down), -1.4, 0.0)), np.sin(a)])
    long = float(np.ptp(body[:, 1:] @ axis))
    cell = 0.04 * long
    volume = cell ** 2 * sum(a + b for a, b in _wide(body, cell).values())
    for side, sign in SIDES:
        mine = [names.index(f"{side} wing {k}") for k in range(1, 6)]
        on = np.flatnonzero(its.weights[:, mine].sum(1) > 0.95)
        if not len(on):
            raise NotFound(f"its {side} wing hardly moves with its own bones")
        on = on[:: max(len(on) // 1500, 1)]
        root, wrist, fingers = at[f"{side} wing 2"], at[f"{side} wing 4"], at[f"{side} wing 5"]
        p, share = points[on] - root, its.weights[on][:, mine]
        # The body beside it, in the frame of its trunk: how wide it is so far back and so high.
        flank = np.stack([body[:, 0], (body - root)[:, 1:] @ axis, (body - root)[:, 1:] @ (-axis[1], axis[0])], 1)
        wide = _wide(flank, cell)
        arm = abs(wrist[0] - root[0])
        fan = float(np.abs(p[:, 0]).max()) - arm
        sweep = np.radians(88) - float(np.arctan2(fingers[1] - wrist[1], abs(fingers[0] - wrist[0])))
        squeeze = min(0.62 * float(np.ptp(flank[:, 2])), 0.8 * arm) / (1.15 * arm)
        rest = max(float(flank[:, 1].max()), 0.4 * long)  # from the shoulder to the trunk's end
        short = min(1.0, 1.25 * rest / max(float(np.quantile(p[:, 1], 0.98)), 0.95 * fan))
        found = np.inf, np.radians(80), 0.0
        for roll in np.radians(np.arange(50, 111, 5)):
            for yaw in np.radians(np.arange(-20, 21, 4)):
                pose = _posed(p, share, sign, wrist - root, fingers - root, roll, yaw, squeeze, short, sweep)
                has = np.array([wide.get(k, (np.nan, np.nan))[sign < 0] for k in map(tuple, np.round(pose[:, 1:] / cell).astype(int).tolist())])
                off = sign * (pose[:, 0] + root[0]) - has
                ok = np.isfinite(off)
                if ok.sum() >= 20:
                    cost = float(np.mean(np.where(off[ok] < 0, -0.8 * off[ok], off[ok]))) / long + 0.15 * float(1 - ok.mean()) + 0.05 * abs(yaw)
                    found = min(found, (cost, roll, yaw))
        best.append((*found[1:], squeeze, short, sweep))
    return {"volume": volume} | dict(zip(("slope", "roll", "yaw", "squeeze", "short", "sweep"), map(float, (np.arctan2(-axis[1], axis[0]), *np.mean(best, 0)))))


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
