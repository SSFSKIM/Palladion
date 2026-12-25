"""`Sea`: water under a wind, as a formula of place and time (C5, `docs/doperpowers/specs/2026-12-25-water.md`).

It is made of three things that anyone may use: a field that a shader works out (`P.ShaderField`), a surface whose formula
reads it, and a material that reads the same. What is the sea's own is here and in `water.slang`: which waves there are, where
foam comes from, how the sheet lies before the camera."""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import Surface
from palladion.core.fields import Axis, SampledField
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr
from palladion.shader import ShaderField, ShaderMaterial, ShaderSampler, ShaderTexture
from palladion.theme.colors import color as _color
from palladion.theme.colors import srgb_to_linear
from palladion.three_d.coloring import SurfaceHandle, surface_look

from . import spectrum as W

SHADERS = Path(__file__).parent / "water.slang"
SETS, MOMENTS, FOLDING = 6, 16, 4  # as water.slang has them
EARTH = 6.371e6
SHEET = (900, 1200)  # columns and rows of the sheet
PAST_PICTURE = 1.12  # how much further than the picture it reaches


def _waves(stack: np.ndarray) -> SampledField:
    """The waves of a tile, for each state of the sea, as a shader reads them."""
    f = SampledField(Axis(stack.shape[2], 0, 1), Axis(stack.shape[1], 0, 1), Axis(stack.shape[0], 0, 1))
    f.constant("waves", np.stack([stack.real, stack.imag], -1))
    return f


class Sea(SurfaceHandle):
    """The sea, or any water that a wind moves. `wind` is how fast it blows, in m/s ten metres up: 3 ripples it, 8 makes white
    caps here and there, 14 is rough, 22 a storm. A number blows along +x, a vector its own way. `fetch` is how many metres of
    open water it has blown over, `depth` how deep it is, `swell` how high the long waves are that come from elsewhere, `foam`
    how much of the foam that such a wind makes there is (0: none)."""

    def __init__(self, wind=8.0, *, fetch: float | None = None, depth: float = math.inf, swell: float | None = None, size=None,
                 at=(0.0, 0.0), color="#08242c", foam: float = 1.0, chop: float = 1.0, sun=None, resolution=SHEET, seed: int = 3,
                 key: str | None = None):
        blows = np.atleast_1d(np.asarray(wind, float))
        speed, way = float(np.linalg.norm(blows[:2])), math.atan2(blows[1], blows[0]) if len(blows) > 1 else 0.0
        size = None if size is None else tuple(float(v) for v in np.broadcast_to(size, 2))
        if fetch is None:
            fetch = 3e5 if size is None else max(size)
        self_ = self.__dict__
        wind_waves = W.wind_sea(speed, fetch, depth, way)
        hs = wind_waves.height
        if swell is None:
            swell = .35 * hs if size is None else 0.0
        s = wind_waves
        if swell > 0:
            s = s + W.swell(swell, max(60 * swell, 1.6 * wind_waves.peak), way + .5)
        tiles = W.Tiles(max(W.ACROSS * wind_waves.peak, 5.5 * max(60 * swell, 1.6 * wind_waves.peak) if swell > 0 else 0), way, seed)
        cs = [tiles.waves(i, s) for i in range(4)]
        hs = 4 * math.sqrt(sum(float((np.abs(c) ** 2).sum()) / 2 for c in cs))
        t = X.time() + 100.0
        state = [(1.0, t)] + [(0.0, 0.0)] * (SETS - 1)
        deep = min(depth, 1e5)
        fields, lost = [], np.zeros((5, 12), np.float32)
        for i, (c, length) in enumerate(zip(cs, tiles.lengths)):
            waves = _waves(c[None])
            for what, most in enumerate(W.largest(c, length, chop)):
                fields.append(ShaderField(SHADERS, "Waves", x=(0, length, "repeat"), y=(0, length, "repeat"), cells=(W.N, W.N),
                                          range=(tuple(-most), tuple(most)), waves=waves.column("waves"),
                                          values=dict(sets=state, length=length, depth=deep, chop=chop, what=what)))
            lost[i, :10] = W.slope_lost(c, length)
        under = max(.5 * s.slopes - .5 * sum(W.slope_all(c, l) for c, l in zip(cs, tiles.lengths)), .0012)
        # foam
        every = max(.18, .03 * math.sqrt(wind_waves.peak))
        moment = X.floor(t / every)
        cover = min(3.84e-6 * speed**3.41 * .35 * foam, .3)
        fold = float(np.quantile(W.squeezed(cs[:3], tiles.lengths, tiles.turns, chop), cover)) if foam > 0 else -9.0
        then = [(1.0, (moment + 1.0) * every)] + [(0.0, 0.0)] * (SETS - 1)
        small = [_waves(W.small(c)[None]).column("waves") for c in cs[:3]]
        boxes = ShaderTexture(SHADERS, "Before", size=(W.SMALL * MOMENTS, W.SMALL * FOLDING), one=small[0], two=small[1], three=small[2],
                              four=small[0], values=dict(sets=then, asked=[(0.0, 0.0)] * SETS, lengths=(*tiles.lengths[:3], 0.0), every=every,
                                                         depth=deep, chop=chop))
        past = ShaderTexture(SHADERS, "BeforeCopies", size=(W.SMALL * MOMENTS, 2 * W.SMALL * FOLDING), boxes=boxes)
        lace = ShaderTexture(SHADERS, "Lace", size=(2048, 2048), cells=8)
        # the sheet
        self_["_eye"] = eye = [ValueTracker(v) for v in (0.0, 0.0, 10.0)]
        self_["_looks"] = looks = [ValueTracker(v) for v in (0.0, .1, .2, .36)]  # azimuth, elevation, the picture's half height and width
        self_["_sun"] = shines = [ValueTracker(v) for v in (.4, .8, .45, 5.0, 4.8, 4.4)]  # towards it, and its light
        top = 1.1 * hs
        lay = _lay([v.value for v in eye], [v.value for v in looks], top, size, at)
        nu, nv = resolution

        def surface(u, v):
            x, y, cell, away = _place(lay, u, v, nu, nv)
            p = [x, y, -away * away / (2 * EARTH)]
            for i in range(4):
                a = tiles.turns[i]
                c, z = math.cos(a), math.sin(a)
                m = [fields[2 * i].mean(c * x + z * y, -z * x + c * y, width=cell, component=k) for k in range(3)]
                p = [p[0] + c * m[0] - z * m[1], p[1] + z * m[0] + c * m[1], p[2] + m[2]]
            return tuple(p)

        body = tuple(srgb_to_linear(_color(color)))
        self_["material_"] = look = ShaderMaterial(
            SHADERS, "Water", **{f"{w}{i}": fields[2 * (i % 4) + j] for i in range(5) for j, w in enumerate(("moved", "slopes"))}, past=past, lace=lace,
            smooth=ShaderSampler(wrap="repeat"), values=dict(
                turns=[(math.cos(a), math.sin(a)) for a in (*tiles.turns, 0.0)], lengths=[*tiles.lengths, 0.0],
                slope_lost=[tuple(map(float, r)) for r in lost.reshape(-1, 4)],
                squeeze_all=(*(W.squeeze_all(c, l, chop) for c, l in zip(cs[:3], tiles.lengths)), 0.0), under=under,
                body=color, through="#2f8f86", sun=tuple(v.value for v in shines[:3]), sun_light=tuple(v.value for v in shines[3:]), top=top,
                foam=(fold, .08, 6.0, 1.6) if foam > 0 else (0.0, 1.0, 1.0, 0.0), clock=(t - moment * every, every), wind=(math.cos(way), math.sin(way)),
                streaks=float(np.clip((speed - 8) / 8, 0, 1)), show=0, **lay))
        node = Surface(surface, samples=(nu + 1, nv + 1), double_sided=True, casts_shadows=False, key=key, type_name="Sea")
        surface_look(node, "Sea", material=look, color=None, default="height", color_by=None, palette=None, color_range=None, metalness=0.0,
                     roughness=.5, normal=None, occlusion=None)
        node._settle_in = self._settle
        self_["_stated_sun"] = sun
        self_["height"] = hs
        self_["report"] = f"peak {wind_waves.peak:.1f} m, swell {swell:.1f} m, Hs {hs:.2f} m, tiles {np.round(tiles.lengths, 2)}, under {under:.4f}, every {every:.2f}, fold {fold:.3f}, body {np.round(body, 4)}"
        super().__init__(node)

    def _settle(self, scene) -> None:
        """Lays the sheet before the scene's camera and takes its sun: once the scene is whole."""
        camera = scene.camera
        node = camera.node
        for k, v in enumerate(self._eye):
            v.set_value(node.read("translation", k))
        half = X.tan(0.5 * camera.fov)
        w, h = scene.core.frame_size
        for v, of in zip(self._looks, (camera.azimuth, camera.elevation, half, half * (w / h))):
            v.set_value(of)
        node.far = max(node.far if isinstance(node.far, float) else 0.0, 2e5)
        sun = self._stated_sun
        if sun is not None:
            (a, b, c), light = sun
            n = math.sqrt(a * a + b * b + c * c)
            for v, of in zip(self._sun, (a / n, b / n, c / n, *light)):
                v.set_value(of)


def _held(v, low, high):
    return X.minimum(X.maximum(v, low), high)


def _lay(eye, looks, top: float, size, at) -> dict:
    """The numbers of `water.slang`'s Sheet."""
    turn, down, half_high, half_wide = looks
    se, ce = X.sin(down), X.maximum(X.cos(down), 1e-3)
    h = eye[2]
    high = X.maximum(h, .5 * top + .05)  # rows are laid out as from here
    reach = PAST_PICTURE * half_high
    first = X.maximum(se + reach * ce, .02) * high / X.maximum(h - top, .15 * high)
    sees = 3570.0 * (X.sqrt(X.maximum(h, 0.0) + .01) + math.sqrt(top)) + 50.0
    last = X.minimum(X.maximum((se - reach * ce) * _held((h - top) / high, .3, 1.0), high / sees), .98 * first)
    return dict(foot=(eye[0], eye[1]), ahead=(-X.cos(turn), -X.sin(turn)), looks=(se, ce, PAST_PICTURE * half_wide, high),
                rows=((se - first) / ce, (se - last) / ce, last / first, .8 * top),
                within=(float(at[0]), float(at[1]), *((0.0, 0.0) if size is None else (size[0] / 2, size[1] / 2))), within_turn=(1.0, 0.0))


def _place(lay: dict, u, v, nu: int, nv: int):
    """Sheet.place of `water.slang` as a formula: x, y, how wide a cell is there, and how far from under the camera."""
    (se, ce, wide, high), (b0, b1, flat, past) = lay["looks"], lay["rows"]
    q = X.sqrt(X.sqrt(flat))
    r = 1.0 + (q - 1.0) * v
    r2 = r * r
    share = (1.0 - r2 * r2) / (1.0 - flat)
    b = b0 + (b1 - b0) * share
    down = X.maximum(se - b * ce, 1e-7)
    before = 1.0 - v
    before = before * before
    far = high * (ce + b * se) / down - past * before * before
    side = wide * high / down
    aside = (2.0 * u - 1.0) * (side + past)
    (ax, ay), (fx, fy) = lay["ahead"], lay["foot"]
    steep = (b1 - b0) * -ce / (1.0 - flat) * 4.0 * r2 * r * (1.0 - q)  # how fast `down` changes along v
    along = high / (down * down) * X.maximum(steep, 0.0 - steep) / nv
    cell = X.maximum(2.0 * (side + past) / nu, .6 * along)
    x, y = fx + ax * far + ay * aside, fy + ay * far - ax * aside
    ox, oy, sx, sy = lay["within"]
    if sx:
        x, y = _held(x, ox - sx, ox + sx), _held(y, oy - sy, oy + sy)
    return x, y, cell, X.sqrt(far * far + aside * aside)


def settle(scene) -> None:
    """Has every sea of the scene take what it needs of it."""
    stack = [scene.core.root]
    while stack:
        n = stack.pop()
        if (of := n.__dict__.get("_settle_in")) is not None:
            of(scene)
        stack.extend(n.children)
