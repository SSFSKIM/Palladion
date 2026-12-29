"""What lies inside a face and on its lids: two eyes that turn, each a ball with its iris in a dish and a clear front; teeth and a
tongue that go with the jaw; lashes that go with the lids."""

from __future__ import annotations

from dataclasses import dataclass, field, replace

import numpy as np

from ..clean import groups
from ..colour import lab, rgb, step
from ..rays import Rays, across, dot, unit
from . import detect, plain
from .head import Head
from .plain import IRIS, LIDS, SIDES
from .surface import Near, Surface

WHITE = np.array([.90, .865, .835])


@dataclass
class Ball:
    """An eye: where its middle is, its size, how far its iris reaches as an angle from there and the pupil in it, the colours of its iris and its white."""

    middle: np.ndarray
    size: float
    iris: float
    pupil: float
    colour: np.ndarray
    white: np.ndarray


@dataclass
class Within:
    balls: list[Ball]
    meshes: dict[str, Surface] = field(default_factory=dict)


def filled_in(face: plain.Face, head: Head, picture: np.ndarray | None, log=lambda *_: None, fine: bool = True) -> Within:
    """``picture``: that of the face from near, which shows the eyes better than any mesh of it does. ``fine``: for somebody seen near; one who isn't has
    few triangles, and eyes and lashes may not take half of them."""
    out = Within(balls(face, head, picture, log))
    for side, b in zip(SIDES, out.balls):
        out.meshes[f"{side} eye"], out.meshes[f"{side} cornea"] = eyeball(b, SIDES.index(side), *(() if fine else (16, 2)))
    out.meshes["lashes"] = lashes(face, head, out.balls, lashed(picture), log, *(() if fine else (42, 20)))
    out.meshes["teeth"], out.meshes["tongue"] = mouth(face, head, log)
    return out


# -- eyes -----------------------------------------------------------------------------------------------------------------
def balls(face: plain.Face, head: Head, picture: np.ndarray | None, log) -> list[Ball]:
    room, v, looks = head.room, head.marks.view, head.room.looks
    seen = None if picture is None else detect.face(picture)
    if seen is None:
        picture, seen = v.picture(0), np.c_[head.marks.pixels, np.zeros(478)]
    marks, out = seen[:, :2], []
    y, x = np.mgrid[:picture.shape[0], :picture.shape[1]] + .5
    for k, side in enumerate(SIDES):
        its, e = room.eyes[k], face.eyes[k]
        ends, ring = marks[[LIDS[side][0][0], LIDS[side][0][-1]]], marks[list(IRIS[side])]
        at, r = (looks[k].at, looks[k].r) if looks else (ring[0], float(np.median(np.linalg.norm(ring[1:] - ring[0], axis=1))))
        q, low = np.hypot(x - at[0], y - at[1]) / r, y - at[1]
        some = lab(picture[(q > .5) & (q < .85) & (low > -.2 * r)] / 255)
        c = looks[k].colour if looks else np.array([30., 5, 8]) if len(some) < 12 else np.median(some[(some[:, 0] <= np.percentile(some[:, 0], 75)) & (some[:, 0] >= np.percentile(some[:, 0], 8))], 0)
        c = np.array([np.clip(c[0], 17, 62), *(c[1:] * min(1.0, 34 / max(np.hypot(*c[1:]), 1e-6)))])
        beside = np.abs((np.c_[x.ravel(), y.ravel()] - ends[0]) @ (ends[1] - ends[0]) / ((ends[1] - ends[0]) ** 2).sum() - .5).reshape(q.shape)
        bright = lab(picture[(q > 1.12) & (beside < .4) & (np.abs(low) < .45 * r)] / 255)
        white = lab(WHITE)
        if len(bright) > 12:
            bright = np.median(bright[bright[:, 0] >= np.percentile(bright[:, 0], 60)], 0)
            if np.hypot(*bright[1:]) < 16:
                white = np.array([np.clip(bright[0] + 8, 76, 91), *(.6 * white[1:] + .4 * bright[1:])])
        out.append(Ball(room.there(its.middle), room.size * its.size * e.r, its.iris, its.pupil, c, white))
    mean = lambda name: np.mean([getattr(b, name) for b in out], axis=0)  # noqa: E731
    if np.linalg.norm(out[0].colour - out[1].colour) < 14:  # else they are of two colours
        out = [replace(b, colour=mean("colour")) for b in out]
    out = [replace(b, iris=float(mean("iris")), pupil=float(mean("pupil")), white=mean("white")) for b in out]
    log(f"its iris is {np.degrees(out[0].iris):.0f} degrees wide each way, of colour {(rgb(out[0].colour) * 255).round().astype(int).tolist()}, the pupil {out[0].pupil:.2f} of it")
    return out


def eyeball(b: Ball, k: int, around: int = 32, each: int = 1) -> tuple[Surface, Surface]:
    """The ball, whose iris is a shallow dish, and its clear front that bulges before it. It looks to -y. ``each``: of its rings only every so many."""
    t = np.arange(around) / around * 2 * np.pi
    a = np.concatenate([np.linspace(0, b.iris, 7), np.linspace(b.iris * 1.06, 2.0, 10)])
    a, c = np.r_[a[:7:each], a[7::each], a[-1:]] if each > 1 else a, np.linspace(0, b.iris * 1.3, 8 // each + 1)

    def made(ahead, aside, spread):
        rows = np.stack([np.outer(aside, np.cos(t)), np.repeat(-ahead[:, None], around, 1), np.outer(aside, np.sin(t))], -1)
        i, j = np.meshgrid(np.arange(len(ahead) - 1), np.arange(around), indexing="ij")
        n = (j + 1) % around
        f = plain.three(np.stack([i * around + j, i * around + n, (i + 1) * around + n, (i + 1) * around + j], -1).reshape(-1, 4))
        uv = np.stack([.5 + np.outer(spread, np.cos(t)), .5 - np.outer(spread, np.sin(t))], -1).reshape(-1, 2)
        s = Surface(rows.reshape(-1, 3) * b.size, f, uv[f])
        far = across(s.points, s.faces)
        if (dot(far, s.points[s.faces].mean(1)) < 0).mean() > .5:
            s = replace(s, faces=s.faces[:, ::-1], uv=s.uv[:, ::-1])
        s = s.only(np.linalg.norm(far, axis=1) > 1e-14)
        return replace(s, points=s.points + b.middle)

    iris = a <= b.iris
    ahead = np.where(iris, np.cos(b.iris) - .05 * (1 - (a / b.iris) ** 2), np.cos(a))
    aside = np.where(iris, np.sin(b.iris) * a / b.iris, np.sin(a))
    ball = made(ahead, aside, np.where(iris, a / b.iris * .25, .25 + (a - b.iris) / (2.0 - b.iris) * .24))
    ball.pictures["colour"] = iris_picture(b, k)
    ball.pictures["rough"] = wet()
    out = np.clip(1 - c / (b.iris * 1.3), 0, 1)
    q = .994 + .105 * out * out * (3 - 2 * out)  # it rises out of the ball: at its rim it would show through a lid
    front = made(q * np.cos(c), q * np.sin(c), c / c[-1] * .45)
    front.pictures["colour"] = np.full((4, 4, 3), 255, "u1")
    return ball, front


def wet(size: int = 256, white: float = .22) -> np.ndarray:
    """How rough the ball is, laid out as ``iris_picture``. The white is wet. The iris lies in water behind the clear front and has no gloss of its own: it is
    nearly flat, so with one it mirrors a whole lamp at once, and a head that turns has blind grey eyes for a moment."""
    y, x = (np.mgrid[:size, :size] + .5) / size - .5
    return np.round(255 * (1 - (1 - white) * step(np.hypot(x, y) / .25, .96, 1.07))).astype("u1")


def iris_picture(b: Ball, k: int, size: int = 768) -> np.ndarray:
    """The iris fills the middle half of the picture, the white of the eye the rest. In it are the shade that the upper lid throws and the red of the
    inner corner; both are soft, for the eye turns."""
    y, x = (np.mgrid[:size, :size] + .5) / size - .5
    q, a = np.hypot(x, y) / .25, np.arctan2(-y, x)
    rng = np.random.default_rng(3)
    ways = sum(w * np.sin(a * n + p + 3 * q * s) for n, w, p, s in zip(rng.integers(20, 130, 14), rng.uniform(.4, 1, 14), rng.uniform(0, 7, 14), rng.uniform(-1, 1, 14))) / 14
    c, white = rgb(b.colour), rgb(b.white)
    inner = np.clip((q - b.pupil) / (1 - b.pupil), 0, 1)
    iris = c * (.80 + .55 * np.clip(1 - 1.4 * inner, 0, 1) + .42 * ways)[..., None] + np.array([.14, .09, .03]) * np.clip(1 - np.abs(inner - .12) / .16, 0, 1)[..., None] * .5
    iris = iris * (1 - .55 * np.clip((q - .82) / .16, 0, 1) ** 1.5)[..., None]
    hole = step(q, b.pupil * .94, b.pupil * 1.05)[..., None]
    iris = iris * hole + .012 * (1 - hole)
    turn = np.where(q < 1, q * b.iris, b.iris + (q - 1) * (2.0 - b.iris) / .96)  # how far from the middle of the look, up and aside
    high, side = turn * np.sin(a), turn * np.cos(a)
    ball = np.broadcast_to(white, (*q.shape, 3)) * (1 - np.array([.02, .16, .18]) * np.clip((q - 1.3) / .8, 0, 1)[..., None])
    red = (.55 * step(side * (-1 if k == 0 else 1), .72, 1.05))[..., None]  # its left eye has the nose at its right
    ball = ball * (1 - red) + np.array([.80, .50, .46]) * red
    ball = ball * (1 - .20 * step(np.abs(side), .55, 1.0))[..., None]
    edge = step(q, .94, 1.07)[..., None]
    im = iris * (1 - edge) + ball * edge
    im = im * (1 - .40 * step(high, .04, .50)[..., None] * (.9, 1, 1))
    return (np.clip(im, 0, 1) * 255 + .5).astype(np.uint8)


# -- lashes ---------------------------------------------------------------------------------------------------------------
def lashed(picture: np.ndarray | None) -> float:
    """How strongly a face in a picture has lashes, from 0, none that one would see, to 1: by how dark it is just over the line of the upper lids."""
    from scipy.ndimage import map_coordinates

    seen = None if picture is None else detect.face(picture)
    if seen is None:
        return .4
    light, marks, much = lab(picture / 255.0)[..., 0], seen[:, :2], []
    for side in SIDES:
        line, ring, corners = marks[LIDS[side][0]], marks[list(IRIS[side])], marks[LIDS[side][1]].mean(0)
        r = float(np.median(np.linalg.norm(ring[1:] - ring[0], axis=1)))
        far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
        p = np.stack([np.interp(np.linspace(0, far[-1], 81), far, line[:, k]) for k in (0, 1)], 1)
        go = np.gradient(p, axis=0)
        up = unit(np.stack([go[:, 1], -go[:, 0]], 1))
        up *= np.sign((up * (p - corners)).sum(1).mean())
        off = np.linspace(0, 1.3, 53)
        q = p[:, None] + off[None, :, None] * r * up[:, None]
        v = map_coordinates(light, [q[..., 1], q[..., 0]], order=1, mode="nearest")
        dark = np.clip(np.median(v[:, off > .5]) - v - 10, 0, 25) / 25
        much.append(float(dark[:, (off > .15) & (off < .30)].mean()))
    return float(step((max(much) + np.mean(much)) / 2, .02, .75))


def lashes(face: plain.Face, head: Head, eyes: list[Ball], much: float, log, upper: int = 84, lower: int = 40) -> Surface:
    """Thin blades that stand on the lids' edges and turn with them about the ball, dark as the brows are; as long and as many as the picture shows (``much``)."""
    upper, lower = (max(int(n * (.35 + .65 * much)), 8) for n in (upper, lower))
    room, rng = head.room, np.random.default_rng(5)
    points, faces, count, moved = [], [], 0, {n: [] for n in head.shapes}
    along = np.linspace(0, 1, 4)
    for e, its, b in zip(face.eyes, room.eyes, eyes):
        a, u, f = (room.turn @ its.turn @ v for v in (e.a, e.u, e.f))
        for many, sign, long in ((upper, 1, .08 + .24 * much), (lower, -1, .05 + .13 * much)):
            t = np.linspace(.03, .92, many) + rng.normal(size=many) * .003  # from the outer corner to the inner one
            two, share = e.lip(face, t, sign > 0)
            at_root = lambda v: (v[two] * share[..., None]).sum(1)  # noqa: B023, E731
            root = at_root(head.at_rest)
            out = unit(root - b.middle - ((root - b.middle) @ a)[:, None] * a)
            up = unit(sign * np.cross(a, out) * np.sign(np.cross(a, f) @ u))
            l = long * b.size * (.55 + .45 * np.sin(np.pi * np.clip(t * .8 + .35, 0, 1)) ** .8 * (1.15 - .5 * t)) * rng.uniform(.72, 1.1, many)
            fan = a * -1.0  # the outer corner lies there
            aside = (fan[None] * (.55 * (.55 - t) + rng.normal(size=many) * .11)[:, None])
            s = along[None, :, None]
            line_ = root[:, None] + l[:, None, None] * ((out + aside)[:, None] * s * (1 - .18 * s) + up[:, None] * (.08 * s + .45 * s ** 1.8))
            wide = .0085 * b.size * (1.0 if sign > 0 else .75) * (1 - along ** 1.6 * .85)[None, :, None] * a
            blade = np.stack([line_ - wide, line_ + wide], 2).reshape(many, -1, 3)
            i = np.arange(3) * 2
            quads = np.stack([i, i + 1, i + 3, i + 2], 1)
            faces.append((plain.three(quads)[None] + count + np.arange(many)[:, None, None] * 8).reshape(-1, 3))
            count += 8 * many
            points.append(blade.reshape(-1, 3))
            angle = lambda p: np.arctan2((p - b.middle) @ u, (p - b.middle) @ f)  # noqa: B023, E731

            def gone(d, root=root, blade=blade, a=a, angle=angle):
                """The blades with their roots moved by so much, and turned as far as those then stand round the ball."""
                by = angle(root + d) - angle(root)
                v = blade - root[:, None]
                w = np.cross(np.broadcast_to(a, v.shape), v) * np.sign(np.cross(a, f) @ u)  # noqa: B023
                on = (v @ a)[..., None] * a
                return ((v - on) * np.cos(by)[:, None, None] + w * np.sin(by)[:, None, None] + on + root[:, None] + d[:, None] - blade).reshape(-1, 3)

            for n, d in head.shapes.items():
                at = at_root(d)
                if n.endswith(".mid"):
                    half = at_root(head.shapes[n[:-4]])
                    moved[n].append(gone(half / 2 + at) - gone(half) / 2)
                else:
                    moved[n].append(gone(at) if np.abs(at).max() > 1e-6 else np.zeros((8 * many, 3)))
    p, f = np.concatenate(points), np.concatenate(faces)
    brow = lab(Near(head.whole.points, head.whole.faces).at(head.whole.colours, Near(head.whole.points, head.whole.faces)(head.marks.at[[105, 334, 66, 296]])))
    tone = rgb(np.array([min(16.0, .5 * np.median(brow[:, 0])) + 22 * (1 - much), *(.5 * np.median(brow[:, 1:], 0))]))
    shapes = {n: np.concatenate(d) for n, d in moved.items()}
    log(f"its lashes are {much:.0%} of the longest")
    return Surface(p, f, np.full((len(f), 3, 2), .5), {"colour": np.full((4, 4, 3), np.round(tone * 255), "u1")}, shapes={n: d for n, d in shapes.items() if np.abs(d).max() > 1e-6})


# -- the mouth ------------------------------------------------------------------------------------------------------------
def mouth(face: plain.Face, head: Head, log) -> tuple[Surface, Surface]:
    d, room, out = plain.data(), head.room, []
    jaw = [n for n in ("jawOpen", "jawForward", "jawLeft", "jawRight", "tongueOut") if n in d["shapes"]]
    for name in ("teeth", "tongue"):
        p, quads = d[f"{name}/points"].astype(float), d[f"{name}/faces"].astype(np.int64)
        uv = d[f"{name}/uv"][d[f"{name}/uv_of"]].astype(float)
        if name == "teeth":  # of the gum only what shows: its lower end comes out through the chin of an open mouth
            of = groups(len(p), quads[:, [0, 1, 2]].ravel(), quads[:, [1, 2, 3]].ravel())
            gum = of == np.bincount(of).argmax()
            from scipy.spatial import cKDTree

            far = np.where(gum, cKDTree(p[~gum]).query(p)[0], 0)
            keep = far[quads].max(1) < .0045
            quads, uv = quads[keep], uv[keep]
        whole = np.ones(len(p))
        here = room(p, p, whole)
        shapes = {n: room(p + plain.moves(n, f"{name}/"), p, whole) - here for n in jaw}
        q, u = np.concatenate([quads[:, :3], quads[:, [0, 2, 3]]]), np.concatenate([uv[:, :3], uv[:, [0, 2, 3]]])
        out.append(Surface(here, q, u, {"colour": d[f"{name}/picture"]}, shapes={n: x for n, x in shapes.items() if np.abs(x).max() > 1e-6}).only(np.arange(len(q))))
    # Nothing of it comes out through a lip, a cheek or the chin, shut, open or smiling: its arch is so narrow and stands so far back as that asks.
    skin = face.three[~face.inner[face.three].any(1) & (np.linalg.norm(head.at_rest[face.three].mean(1) - room.there(room.mouth[1]), axis=1) < .6 * head.marks.wide)]
    wide, rows = head.marks.wide, np.linalg.norm(out[0].shapes["jawOpen"], axis=1)
    lower, middle = rows > .3 * rows.max(), room.there(room.mouth[1])[0]
    aside = np.abs(out[0].points[:, 0] - middle) / np.abs(out[0].points[:, 0] - middle).max()
    posed = lambda at, shapes, pose: at + sum((k * shapes[n] for n, k in pose.items() if n in shapes), np.zeros_like(at))  # noqa: E731

    def told(pose: dict[str, float]):
        x = posed(head.at_rest, head.shapes, pose)
        rays, out_ = Rays(x, skin), unit(across(x, skin))[:, 1] < -.05

        def back(teeth: np.ndarray) -> np.ndarray:
            """How far each point of them must go back to be behind the skin, with a little between."""
            hit = rays.cast(teeth - (0, .012 * wide, 0), np.broadcast_to((0.0, 1.0, 0.0), teeth.shape))
            return np.where((hit.face >= 0) & (hit.far < .10 * wide) & out_[hit.face], hit.far, 0)

        return back

    poses = [{}, {"jawOpen": 1.0}, {"jawOpen": .6, "mouthFunnel": .7}, {"jawOpen": .3, "mouthSmileLeft": 1.0, "mouthSmileRight": 1.0}]
    asks, most = [told(p) for p in poses], lambda off, on: float(np.percentile(off[on], 99.5))
    for narrow in np.arange(1, .79, -.04):
        slim = lambda p: np.c_[middle + (p[:, 0] - middle) * narrow, p[:, 1:]]  # noqa: B023, E731
        teeth = slim(out[0].points)
        by = min(most(asks[0](teeth), aside < .6), .06 * wide)
        if all(most(ask(posed(teeth, out[0].shapes, p) + (0, by, 0)), aside > .6) < .004 * wide for ask, p in zip(asks, poses)):
            break
    out = [replace(s, points=slim(s.points) + (0, by, 0)) for s in out]
    more = min(most(asks[1](posed(out[0].points, out[0].shapes, poses[1])), lower & (aside < .6)), .025 * wide)
    out[0].shapes["jawOpen"] = out[0].shapes["jawOpen"] + np.outer(lower, (0, more, 0))
    out[1].shapes["jawOpen"] = out[1].shapes["jawOpen"] + (0, more, 0)
    log(f"the teeth stand {by / wide * 160:.1f} mm further back than the plain ones in an arch {narrow:.2f} as wide, the lower ones {more / wide * 160:.1f} more in an open mouth (on a face 16 cm wide)")
    return out[0], out[1]
